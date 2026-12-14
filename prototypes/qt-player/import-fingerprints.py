"""Convert a private copy of Player's Library-v1 into the Qt signature cache."""
import argparse
import base64
import datetime
import hashlib
import json
import os
from pathlib import Path
import plistlib
import struct
import tempfile


def recording(item):
    identity = item["identity"]
    modified = identity["modified"]
    if isinstance(modified, datetime.datetime):
        epoch = datetime.datetime(1970, 1, 1, tzinfo=modified.tzinfo)
        modified = (modified - epoch).total_seconds()
    else:
        modified += 978307200  # Swift JSON dates use the 2001 epoch.
    # Swift dates round to microseconds. Qt truncates the file's nanoseconds
    # to milliseconds. Recover that exact stamp for the same local inode.
    stamp = round(modified * 1000)
    path = Path(identity["path"])
    if path.is_absolute():
        try:
            info = path.stat()
            if (info.st_ino == identity.get("fileNumber") and info.st_size == identity["size"]
                    and abs(info.st_mtime_ns - round(modified * 1e9)) < 2000):
                stamp = info.st_mtime_ns // 1000000
        except OSError:
            pass  # An offline recording still supplies evidence.
    interval = item.get("interval", {})
    visual = item.get("playbackInterval", {})
    return dict(path=identity["path"], size=identity["size"], modified=stamp,
                stream=item["stream"], ordinal=item["audioOrdinal"], count=item["audioTrackCount"],
                language=item.get("language", ""), duration=item["duration"], hash=item.get("fingerprintID", ""),
                start=interval.get("start", 0), end=interval.get("end", 0),
                visualStart=visual.get("start", 0), visualEnd=visual.get("end", 0))


def convert(source):
    data = source.read_bytes()
    obj = plistlib.loads(data) if source.suffix == ".plist" else json.loads(data)
    prefix = {"intro": "start-", "outro": "end-"}[obj["kind"]]
    words = obj["words"]
    if not 180 < len(words) <= 7302:
        raise ValueError("invalid window length")
    raw = struct.pack(f"<{len(words)}I", *words)
    if "members" in obj:
        from uuid import UUID
        name = f'{UUID(obj["id"])}.theme'
        result = dict(required=obj["requiredEvidence"], offset=obj["offset"],
                      members=[recording(m) for m in obj["members"]])
    else:
        result = recording(obj)
        result["hash"] = hashlib.sha256(raw).hexdigest()
        path_id = hashlib.sha256(result["path"].encode()).hexdigest()
        name = f'{path_id}-{int(result["stream"])}.window'
    result["words"] = base64.b64encode(raw).decode()
    return prefix + name, json.dumps(result, separators=(",", ":"), allow_nan=False).encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path, help="Copied Library-v1 directory")
    parser.add_argument("destination", type=Path, help="Qt signatures-v1 directory")
    parser.add_argument("--limit-mb", type=int, required=True)
    args = parser.parse_args()
    if not args.library.is_dir() or args.library.resolve() in (args.destination.resolve(), *args.destination.resolve().parents):
        parser.error("Use a separate Qt cache and a valid source library")
    if not 0 <= args.limit_mb <= 1000:
        parser.error("Invalid cache budget")
    args.destination.mkdir(mode=0o700, parents=True, exist_ok=True)
    used = sum(p.stat().st_size for p in args.destination.iterdir() if p.suffix in (".theme", ".window", ".sig"))
    counts = {"theme": 0, "window": 0, "skipped": 0}
    files = [f for f in args.library.rglob("*") if f.suffix in (".plist", ".json") and f.is_file() and not f.is_symlink()]
    for path in sorted(files, key=lambda p: ("Templates-v1" not in p.parts, -p.stat().st_mtime)):
        try:
            if path.stat().st_size > 2 * 1024 * 1024:
                raise ValueError("oversized entry")
            name, data = convert(path)
        except (ValueError, TypeError, KeyError, OverflowError, struct.error, plistlib.InvalidFileException):
            counts["skipped"] += 1
            continue
        target = args.destination / name
        if target.exists() or used + len(data) > args.limit_mb * 1000000:
            counts["skipped"] += 1
            continue
        with tempfile.NamedTemporaryFile(dir=args.destination, delete=False) as output:
            output.write(data)
        try:
            os.utime(output.name, ns=(path.stat().st_mtime_ns, path.stat().st_mtime_ns))
            os.link(output.name, target)
        finally:
            os.unlink(output.name)
        used += len(data)
        counts[target.suffix[1:]] += 1
    print(counts, "Total cache bytes", used)


if __name__ == "__main__":
    main()
