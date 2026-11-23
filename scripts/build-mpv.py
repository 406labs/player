#!/usr/bin/env python3
"""Build Player's pinned libmpv; never install into Homebrew or system paths."""
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / '.build/vendor/mpv'
PREFIX = CACHE / 'install'
VERSION = '0.42.0'
SOURCE_SHA = 'bcfebbfa2b65a6d88dc97ea18117831072373e38b5785a2afb874ed4df5070dd'
TOOLS = ['meson==1.12.1', 'ninja==1.13.2']
PATCH = ROOT / 'Support/mpv/optional-gpu-timers.patch'


def run(args, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, **kwargs)


def output(args):
    return subprocess.check_output(args, text=True).strip()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    CACHE.mkdir(parents=True, exist_ok=True)
    brew = output(['brew', '--prefix'])
    env = os.environ.copy()
    env['PKG_CONFIG_PATH'] = ':'.join([
        str(PREFIX / 'lib/pkgconfig'), f'{brew}/lib/pkgconfig',
        f'{brew}/opt/libarchive/lib/pkgconfig', f'{brew}/opt/luajit/lib/pkgconfig',
        env.get('PKG_CONFIG_PATH', ''),
    ])
    tool_dir = CACHE / 'tools'
    if not (tool_dir / 'bin/python').exists():
        run([sys.executable, '-m', 'venv', tool_dir])
    # Revalidate the environment after Python upgrades or manual cache changes.
    versions = subprocess.run([
        str(tool_dir / 'bin/python'), '-c',
        'import importlib.metadata as m, json; '
        'print(json.dumps(["meson=="+m.version("meson"), "ninja=="+m.version("ninja")]))',
    ], capture_output=True, text=True)
    if versions.returncode or json.loads(versions.stdout) != TOOLS:
        run([tool_dir / 'bin/python', '-m', 'pip', 'install', *TOOLS])
    env['PATH'] = str(tool_dir / 'bin') + os.pathsep + env['PATH']

    options = [
        '--buildtype=release', f'--prefix={PREFIX}', '--libdir=lib',
        f'--sysconfdir={brew}/etc', '-Dcplayer=false', '-Dlibmpv=true',
        '-Dbuild-date=false', '-Djavascript=enabled', '-Dlua=luajit',
        '-Dlibarchive=enabled', '-Duchardet=enabled', '-Dvulkan=enabled',
        '-Dmanpage-build=disabled', '-Dhtml-build=disabled',
    ]
    inputs = {
        'mpv_version': VERSION, 'source_sha256': SOURCE_SHA,
        'patch_sha256': digest(PATCH), 'build_tools': TOOLS, 'options': options,
        'architecture': platform.machine(), 'compiler': output(['clang', '--version']),
        'sdk': output(['xcrun', '--show-sdk-path']),
        'sdk_version': output(['xcrun', '--show-sdk-version']),
        'homebrew_packages': sorted(output(['brew', 'list', '--formula', '--versions']).splitlines()),
        'build_environment': {k: env.get(k, '') for k in [
            'CC', 'CFLAGS', 'CPPFLAGS', 'LDFLAGS', 'SDKROOT',
            'MACOSX_DEPLOYMENT_TARGET', 'PKG_CONFIG_PATH',
        ]},
    }
    key = hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()[:16]
    work = CACHE / key
    source = work / f'mpv-{VERSION}'
    build = work / 'build'
    archive = CACHE / f'mpv-{VERSION}.tar.gz'
    url = f'https://github.com/mpv-player/mpv/archive/refs/tags/v{VERSION}.tar.gz'
    if not archive.exists():
        temporary = archive.with_suffix('.download')
        run(['curl', '--fail', '--location', '--retry', '2', url, '-o', temporary])
        if digest(temporary) != SOURCE_SHA:
            raise RuntimeError('Downloaded mpv archive failed SHA-256 verification')
        temporary.replace(archive)
    if digest(archive) != SOURCE_SHA:
        raise RuntimeError(f'Cached mpv archive failed SHA-256 verification: {archive}')
    manifest = PREFIX / 'player-mpv-build.json'
    library = PREFIX / 'lib/libmpv.2.dylib'
    headers = ['client.h', 'render.h', 'render_gl.h', 'stream_cb.h']
    if manifest.exists() and library.exists():
        cached = json.loads(manifest.read_text())
        public_headers_match = all(
            (PREFIX / 'include/mpv' / name).exists()
            and (source / 'include/mpv' / name).exists()
            and digest(PREFIX / 'include/mpv' / name) == digest(source / 'include/mpv' / name)
            for name in headers)
        if (cached.get('cache_key') == key
                and cached.get('library_sha256') == digest(library)
                and public_headers_match
                and (PREFIX / 'lib/pkgconfig/mpv.pc').exists()
                and all((PREFIX / 'share/player-mpv' / name).exists()
                        for name in ['Copyright', 'LICENSE.GPL', 'LICENSE.LGPL', PATCH.name])):
            print(f'Using cached Player libmpv: {library}')
            return
    if not (work / 'patched').exists():
        # A previous interrupted extraction must not be mistaken for patched source.
        if work.exists():
            shutil.rmtree(work)
        work.mkdir()
        run(['tar', '-xzf', archive, '-C', work])
        run(['patch', '--batch', '-p1', '-i', PATCH], cwd=source)
        (work / 'patched').write_text(inputs['patch_sha256'])
    if not (build / 'build.ninja').exists():
        run(['meson', 'setup', build, source, *options], env=env)
    run(['meson', 'compile', '-C', build, '-j', str(min(os.cpu_count() or 2, 6))], env=env)
    run(['meson', 'install', '-C', build, '--no-rebuild', '--only-changed'], env=env)
    inputs.update(source_url=url, cache_key=key, library_sha256=digest(library))
    manifest.write_text(json.dumps(inputs, indent=2) + '\n')
    licenses = PREFIX / 'share/player-mpv'
    licenses.mkdir(parents=True, exist_ok=True)
    for name in ['Copyright', 'LICENSE.GPL', 'LICENSE.LGPL']:
        shutil.copy2(source / name, licenses / name)
    shutil.copy2(PATCH, licenses / PATCH.name)
    print(f'Built Player libmpv: {library}')


if __name__ == '__main__':
    main()
