#!/usr/bin/env python3
"""Makes player-languages.tar, the optional download that tells which language subtitles are in.

    train.py build FOLDER --fasttext PATH --cld2 cld2-languages.bin
    train.py pack FOLDER

build fetches the texts into FOLDER (about 65 MB), trains and packs. It takes about four minutes,
most of them for the downloads.
pack only puts player-languages.ftz and cld2-languages.bin from FOLDER together again.

fastText is https://github.com/facebookresearch/fastText at v0.9.2, built with make. The CLD2
tables come from internal/cld2_dynamic_data_tool in the revision that Cld2.cmake names.

Only use texts that anyone may use this way, and add each one to LICENSE.txt. Subtitle
collections aren't: their makers never agreed to it. Tatoeba's files grow every week, so a new
run gives a slightly different file. Compare it with the current one on real subtitles before
you publish it, and follow "Changing models" in README.md.
"""
import argparse
import bz2
import hashlib
import io
import json
import random
import re
import subprocess
import tarfile
import urllib.request
from pathlib import Path

TATOEBA = "https://downloads.tatoeba.org/exports/per_language/{0}/{0}_sentences.tsv.bz2"
MASSIVE = "https://amazon-massive-nlu-dataset.s3.amazonaws.com/amazon-massive-dataset-1.1.tar.gz"
# Tatoeba's names for the languages, and the codes Player uses.
LANGUAGES = dict(
    ara="ar", bul="bg", cat="ca", cmn="zh", hrv="hr", ces="cs", dan="da", nld="nl", eng="en", fin="fi", fra="fr", deu="de",
    ell="el", heb="he", hin="hi", hun="hu", ind="id", ita="it", jpn="ja", kor="ko", zsm="ms", nob="no", pes="fa", pol="pl",
    por="pt", ron="ro", rus="ru", slk="sk", spa="es", swe="sv", tha="th", tur="tr", ukr="uk", vie="vi", srp="sr", slv="sl",
    glg="gl", afr="af", est="et", mkd="mk", bel="be", eus="eu", lit="lt", lvs="lv", isl="is", sqi="sq")
# Written forms of a language that Tatoeba keeps apart.
MORE = {"ms": "zlm", "no": "nno"}
PACKED = ("player-languages.ftz", "cld2-languages.bin")


def fetch(address, path, first=None):
    if path.exists():
        return
    print("Fetching", address, flush=True)
    request = urllib.request.Request(address, headers={"Range": f"bytes=0-{first - 1}"} if first else {})
    with urllib.request.urlopen(request, timeout=60) as reply:
        data = reply.read(first)
    path.write_bytes(data)


def tatoeba(folder, name):
    """The oldest sentences of a language. A megabyte of them is plenty."""
    path = folder / f"{name}.tsv.bz2"
    fetch(TATOEBA.format(name), path, 1 << 20)
    text = bz2.BZ2Decompressor().decompress(path.read_bytes()).decode("utf-8", "ignore")
    rows = (line.split("\t") for line in text.split("\n")[:-1])
    return [row[2].strip().lower() for row in rows if len(row) == 3 and row[2].strip()]


def massive(folder):
    path = folder / "massive-1.1.tar.gz"
    fetch(MASSIVE, path)
    found = {}
    with tarfile.open(path) as archive:
        for member in archive:
            name = re.search(r"/data/([a-z]{2})-[A-Z]+\.jsonl$", "/" + member.name)
            if not name:
                continue
            code = {"nb": "no"}.get(name[1], name[1])
            lines = archive.extractfile(member).read().decode().splitlines()
            found.setdefault(code, []).extend(dict.fromkeys(json.loads(line)["utt"].lower() for line in lines))
    return found


def build(folder, fasttext, tables):
    folder.mkdir(parents=True, exist_ok=True)
    chance = random.Random(4)
    commands = massive(folder)
    rows = []
    for name, code in LANGUAGES.items():
        lines = tatoeba(folder, name)
        if code in MORE:
            lines += tatoeba(folder, MORE[code])[:6000]
        chance.shuffle(lines)
        spoken = commands.get(code, [])
        chance.shuffle(spoken)
        lines = lines[:12000] + spoken[:9000]
        if len(lines) < 14000:
            lines = (lines * 4)[:14000]
        rows += [f"__label__{code} {line}" for line in lines]
    chance.shuffle(rows)
    text, model = folder / "text.txt", folder / "player-languages"
    text.write_text("\n".join(rows) + "\n", encoding="utf-8")
    common = ["-input", text, "-output", model, "-thread", "2"]
    subprocess.run([fasttext, "supervised", *common, "-dim", "16", "-minn", "2", "-maxn", "4", "-epoch", "4", "-lr", "0.5",
                    "-bucket", "200000", "-minCount", "1000", "-loss", "softmax"], check=True)
    subprocess.run([fasttext, "quantize", *common, "-qnorm", "-cutoff", "60000", "-retrain", "-epoch", "2"], check=True)
    (folder / PACKED[1]).write_bytes(tables.read_bytes())


def pack(folder):
    """The same files always make the same archive."""
    output = folder / "player-languages.tar"
    contents = [(folder / name).read_bytes() for name in PACKED] + [Path(__file__).with_name("LICENSE.txt").read_bytes()]
    with tarfile.open(output, "w", format=tarfile.USTAR_FORMAT) as archive:
        for name, data in zip((*PACKED, "LICENSE.txt"), contents):
            entry = tarfile.TarInfo(name)
            entry.size, entry.mode = len(data), 0o644
            archive.addfile(entry, io.BytesIO(data))
    data = output.read_bytes()
    print(f"{output}\n{len(data)} bytes, sha256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("action", choices=("build", "pack"))
    parser.add_argument("folder", type=Path)
    parser.add_argument("--fasttext", type=Path)
    parser.add_argument("--cld2", type=Path)
    options = parser.parse_args()
    if options.action == "build":
        if not options.fasttext or not options.cld2:
            parser.error("build needs --fasttext and --cld2")
        build(options.folder, options.fasttext.resolve(), options.cld2)
    pack(options.folder)
