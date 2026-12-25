#!/usr/bin/env python3
"""Compare Whisper models with the transcription helper Player ships.

Run it before changing which model Player recommends or offers. For example:

  compare-models.py --helper build/player-whisper --out /tmp/models \\
    --model turbo=ggml-large-v3-turbo-q5_0.bin --model large=ggml-large-v3.bin \\
    --sample drama:en:episode.mkv:600:300:episode.en.srt --sample film:ja:film.mkv:300:300

A sample is NAME:LANGUAGE:MEDIA:START:SECONDS[:REFERENCE.srt]. Without a
reference, the text is compared with the first model's, which shows how much
two models disagree and not which one is right. Runs go one at a time so they
don't slow each other down. Transcripts stay in the output folder. The table
and results.json hold no dialogue.
"""
import argparse, difflib, json, pathlib, platform, re, statistics, subprocess, sys, time, unicodedata

CUE = re.compile(r"(\d+):(\d+):(\d+)[,.](\d+) --> (\d+):(\d+):(\d+)[,.](\d+)")
# Written without spaces between words, so compared by character.
UNSPACED = {"ja", "zh", "yue", "th", "lo", "my", "km"}


def cues(path):
    text = pathlib.Path(path).read_bytes().decode("utf-8-sig", "replace").replace("\r", "")
    for block in re.split(r"\n\s*\n", text):
        lines = block.strip().split("\n")
        for at, line in enumerate(lines):
            if match := CUE.search(line):
                h, m, s, ms, *_ = map(int, match.groups())
                yield h * 3600 + m * 60 + s + ms / 1000, "\n".join(lines[at + 1:])
                break


def words(text, language):
    # Subtitle files add styling, sound descriptions and speaker names.
    text = re.sub(r"<[^>]*>|\{[^}]*\}|\[[^\]]*\]|\([^)]*\)|(?m:^-?\s*[A-Z][A-Z .']+:)", " ", text)
    text = unicodedata.normalize("NFKC", text).lower().replace("’", "'")
    found = re.findall(r"[^\W_]+(?:'[^\W_]+)*", text)
    return list("".join(found)) if language in UNSPACED else found


def flatten(items, language):
    """Every word, with the start time of the cue it opens or None."""
    result = []
    for start, text in items:
        for at, word in enumerate(words(text, language)):
            result.append((word, start if at == 0 else None))
    return result


def distance(a, b):
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        previous, row[0] = row[0], i
        for j, y in enumerate(b, 1):
            previous, row[j] = row[j], min(row[j] + 1, row[j - 1] + 1, previous + (x != y))
    return row[-1]


def score(reference, result):
    a, b = [w for w, _ in reference], [w for w, _ in result]
    gaps = []
    for i, j, count in difflib.SequenceMatcher(a=a, b=b, autojunk=False).get_matching_blocks():
        if count >= 3 or not count:  # A lone common word can match anywhere.
            gaps += [abs(reference[i + k][1] - result[j + k][1]) for k in range(count)
                     if reference[i + k][1] is not None and result[j + k][1] is not None]
    return {"difference": round(100 * distance(a, b) / max(1, len(a)), 2), "words": len(a), "starts": len(gaps),
            "median_start_gap_ms": round(1000 * statistics.median(gaps)) if gaps else None,
            "starts_over_1s": sum(gap > 1 for gap in gaps)}


def peak_memory(report):
    """In MB. macOS counts GPU buffers in the footprint, not the resident size."""
    if match := re.search(r"(\d+)\s+peak memory footprint", report):
        return round(int(match[1]) / 1e6)
    if match := re.search(r"Maximum resident set size \(kbytes\): (\d+)", report):
        return round(int(match[1]) / 1e3)
    return None


def transcribe(helper, model, language, folder, extra):
    timer = {"Darwin": ["/usr/bin/time", "-l"], "Linux": ["/usr/bin/time", "-v"]}.get(platform.system(), [])
    if timer and not pathlib.Path(timer[0]).exists():
        timer = []
    request = {"action": "transcribe", "model": str(model), "language": language, **extra}
    began = time.monotonic()
    run = subprocess.run([*timer, str(helper)], cwd=folder, input=json.dumps(request).encode(), capture_output=True)
    seconds = time.monotonic() - began
    events = [json.loads(line) for line in run.stdout.splitlines()]
    if not events or events[-1]["event"] != "done":
        sys.exit(f"{model}: {events[-1] if events else run.stderr.decode()}")
    ready = next(e for e in events if e["event"] == "ready")
    return {"seconds": round(seconds, 1), "memory_mb": peak_memory(run.stderr.decode()), "backend": ready["backend"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--helper", required=True, type=pathlib.Path)
    parser.add_argument("--out", required=True, type=pathlib.Path)
    parser.add_argument("--model", required=True, action="append", metavar="NAME=FILE")
    parser.add_argument("--sample", required=True, action="append")
    parser.add_argument("--cpu", action="store_true", help="leave the GPU out")
    options = parser.parse_args()
    models = [entry.split("=", 1) for entry in options.model]
    rows = []
    for sample in options.sample:
        name, language, media, start, length, *reference = sample.split(":")
        start, length, baseline = float(start), float(length), None
        if reference:
            baseline = flatten([(t - start, s) for t, s in cues(reference[0]) if start <= t < start + length], language)
        for label, model in models:
            folder = (options.out / name / label).resolve()
            folder.mkdir(parents=True, exist_ok=True)
            subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-ss", str(start), "-t", str(length), "-i", media,
                            "-vn", "-ac", "1", "-ar", "16000", "-f", "s16le", folder / "audio.pcm"], check=True)
            row = {"sample": name, "language": language, "model": label, "audio_seconds": length,
                   "against": "reference" if reference else models[0][0]}
            row |= transcribe(options.helper.resolve(), pathlib.Path(model).expanduser().resolve(), language, folder,
                              {"cpu": True} if options.cpu else {})
            (folder / "audio.pcm").unlink()
            items = list(cues(folder / "result.srt"))
            text = flatten(items, language)
            baseline = baseline or text
            row |= {"cues": len(items), **score(baseline, text)}
            rows.append(row)
            print(json.dumps(row), flush=True)
            (options.out / "results.json").write_text(json.dumps(rows, indent=1) + "\n")
    print("\n| Sample | Model | Time | Peak memory | Text difference | Median start gap | Starts over 1 s |")
    print("| --- | --- | ---: | ---: | ---: | ---: | ---: |")
    for r in rows:
        print(f"| {r['sample']} ({r['language']}) | {r['model']} | {r['seconds']} s | {r['memory_mb']} MB "
              f"| {r['difference']}% vs {r['against']} | {r['median_start_gap_ms']} ms | {r['starts_over_1s']} of {r['starts']} |")


if __name__ == "__main__":
    main()
