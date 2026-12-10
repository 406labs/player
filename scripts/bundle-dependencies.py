#!/usr/bin/env python3
"""Make dist/Player.app self-contained for distribution.

Copies every non-system dylib that the app, libmpv and the bundled helper tools
(ffmpeg, ffprobe, fpcalc) load into Contents/Frameworks, rewrites their load
commands to @rpath, copies the Homebrew license files of each bundled keg, and
raises LSMinimumSystemVersion to the newest deployment target found.
Signing is left to the caller: every rewritten file must be re-signed.
"""
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys

SYSTEM_PREFIXES = ('/usr/lib/', '/System/Library/')
HELPERS = ['ffmpeg', 'ffprobe', 'fpcalc']
LICENSE_PATTERN = re.compile(r'^(LICEN[CS]E|COPYING|COPYRIGHT|NOTICE|UNLICENSE)', re.IGNORECASE)


def output(args):
    return subprocess.check_output([str(a) for a in args], text=True)


def run(args):
    subprocess.run([str(a) for a in args], check=True)


def load_commands(path):
    """Return (install id, dependencies, rpaths) from a single-architecture Mach-O."""
    install_id, deps, rpaths = None, [], []
    command = None
    for line in output(['otool', '-l', path]).splitlines():
        line = line.strip()
        if line.startswith('cmd '):
            command = line.split()[1]
        elif line.startswith('name ') and command in (
                'LC_ID_DYLIB', 'LC_LOAD_DYLIB', 'LC_LOAD_WEAK_DYLIB',
                'LC_REEXPORT_DYLIB', 'LC_LAZY_LOAD_DYLIB', 'LC_LOAD_UPWARD_DYLIB'):
            name = line[len('name '):].rsplit(' (offset', 1)[0]
            if command == 'LC_ID_DYLIB':
                install_id = name
            else:
                deps.append(name)
        elif line.startswith('path ') and command == 'LC_RPATH':
            rpaths.append(line[len('path '):].rsplit(' (offset', 1)[0])
    return install_id, deps, rpaths


def minimum_os(path):
    command, versions = None, []
    for line in output(['otool', '-l', path]).splitlines():
        fields = line.split()
        if fields[:1] == ['cmd']:
            command = fields[1]
        elif (command, fields[:1]) in (('LC_BUILD_VERSION', ['minos']), ('LC_VERSION_MIN_MACOSX', ['version'])):
            versions.append(tuple(int(p) for p in fields[1].split('.')))
    return max(versions, default=(0,))


def bundle_minimum(machos, declared):
    # Helpers are executed during packaging, and the finished app must launch on this Mac.
    host_version = output(['sw_vers', '-productVersion']).strip()
    host = tuple(int(p) for p in host_version.split('.'))
    host = (host + (0, 0))[:3]
    required = tuple(int(p) for p in declared.split('.'))
    for path in machos:
        minimum = minimum_os(path)
        if (minimum + (0, 0))[:3] > host:
            version = '.'.join(map(str, minimum))
            raise SystemExit(f'{path.name} requires macOS {version}, but this Mac runs {host_version}. '
                             'Use a dependency built for this macOS version or earlier.')
        required = max(required, minimum)
    return '.'.join(map(str, required))


def expand(reference, origin, executable_dir):
    """Expand @loader_path/@executable_path relative to the file's original location."""
    if reference.startswith('@loader_path'):
        return os.path.normpath(origin.parent / reference[len('@loader_path/'):])
    if reference.startswith('@executable_path'):
        return os.path.normpath(executable_dir / reference[len('@executable_path/'):])
    return reference


def resolve(dep, origin, rpaths, executable_dir):
    if dep.startswith('@rpath/'):
        for rpath in rpaths:
            candidate = Path(expand(rpath, origin, executable_dir)) / dep[len('@rpath/'):]
            if candidate.exists():
                return candidate
        return None
    path = Path(expand(dep, origin, executable_dir))
    return path if path.exists() else None


def main():
    app = Path(sys.argv[1]).resolve()
    contents = app / 'Contents'
    frameworks, helpers = contents / 'Frameworks', contents / 'Helpers'
    licenses = contents / 'Resources/Licenses'
    main_dir = contents / 'MacOS'
    brew = Path(output(['brew', '--prefix']).strip())
    frameworks.mkdir(exist_ok=True)
    helpers.mkdir(exist_ok=True)

    # (file inside the app, original location used to resolve relative references, is executable)
    queue = [(main_dir / 'Player', main_dir / 'Player', True)]
    for library in sorted(frameworks.glob('*.dylib')):
        queue.append((library, library, False))
    for name in HELPERS:
        source = Path(os.path.realpath(brew / 'bin' / name))
        if not source.exists():
            raise SystemExit(f'Missing helper tool {brew / "bin" / name}; brew install ffmpeg chromaprint')
        target = helpers / name
        shutil.copy2(source, target)
        target.chmod(0o755)
        queue.append((target, source, True))

    bundled = {}   # real source path -> bundled name
    sources = {}   # bundled name -> real source path
    processed = set()
    while queue:
        path, origin, executable = queue.pop(0)
        if path in processed:
            continue
        processed.add(path)
        install_id, deps, rpaths = load_commands(path)
        executable_dir = origin.parent if executable else main_dir
        changes = []
        for dep in deps:
            if dep.startswith(SYSTEM_PREFIXES):
                continue
            found = resolve(dep, origin, rpaths, executable_dir)
            if found is None:
                raise SystemExit(f'{path.name}: cannot resolve {dep}')
            real = Path(os.path.realpath(found))
            if real.is_relative_to(contents):
                name = real.name
            elif real in bundled:
                name = bundled[real]
            else:
                name = Path(dep).name
                if name in sources:
                    raise SystemExit(f'Two different libraries are named {name}: {sources[name]} and {real}')
                target = frameworks / name
                shutil.copy2(real, target)
                target.chmod(0o644)
                bundled[real], sources[name] = name, real
                queue.append((target, real, False))
            new = f'@rpath/{name}'
            if dep != new:
                changes += ['-change', dep, new]
        own_rpath = '@executable_path/../Frameworks' if executable else '@loader_path'
        for rpath in rpaths:
            # Drop search paths that point back at Homebrew or the build tree.
            if rpath.startswith((str(brew), '/usr/local', '/opt/homebrew', str(Path.cwd()))):
                changes += ['-delete_rpath', rpath]
        if own_rpath not in rpaths:
            changes += ['-add_rpath', own_rpath]
        if not executable:
            changes += ['-id', f'@rpath/{path.name}']
        if changes:
            run(['install_name_tool', *changes, path])

    # Ship the licenses of every bundled Homebrew keg next to mpv's.
    for real, name in bundled.items():
        parts = real.parts
        if 'Cellar' not in parts:
            continue
        index = parts.index('Cellar')
        formula, keg = parts[index + 1], Path(*parts[:index + 3])
        files = [f for f in keg.iterdir() if f.is_file() and LICENSE_PATTERN.match(f.name)]
        if files:
            (licenses / formula).mkdir(parents=True, exist_ok=True)
            for f in files:
                shutil.copy2(f, licenses / formula / f.name)

    # Homebrew bottles target the OS they were built on; never claim support below that.
    machos = [main_dir / 'Player', *frameworks.glob('*.dylib'), *helpers.iterdir()]
    info_path = contents / 'Info.plist'
    info = plistlib.loads(info_path.read_bytes())
    minimum = bundle_minimum(machos, info['LSMinimumSystemVersion'])
    if minimum != info['LSMinimumSystemVersion']:
        info['LSMinimumSystemVersion'] = minimum
        info_path.write_bytes(plistlib.dumps(info))
    print(f'Bundled {len(bundled)} libraries and {len(HELPERS)} helpers; '
          f'minimum macOS {info["LSMinimumSystemVersion"]}')

    # Fail if anything still points outside the app or the OS.
    leaks = []
    for path in [main_dir / 'Player', *frameworks.iterdir(), *helpers.iterdir()]:
        _, deps, rpaths = load_commands(path)
        leaks += [f'{path.name} -> {d}' for d in deps
                  if not d.startswith(SYSTEM_PREFIXES + ('@rpath/', '@executable_path/', '@loader_path/'))]
        leaks += [f'{path.name} rpath {r}' for r in rpaths if r.startswith(('/opt/homebrew', '/usr/local'))]
    if leaks:
        raise SystemExit('Non-bundled references remain:\n  ' + '\n  '.join(leaks))


if __name__ == '__main__':
    main()
