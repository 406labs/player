"""Run matching Swift and Qt headless workloads. Never launches the user's GUI."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time


def usage(pid):
    line = subprocess.check_output(["ps", "-p", str(pid), "-o", "time=,rss="], text=True)
    cpu, rss = line.split()
    seconds = 0.
    for part in cpu.split(":"):
        seconds = seconds * 60 + float(part)
    return time.monotonic(), seconds, int(rss)


def run(args, swift):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        stats, metadata = folder / "stats", folder / "metadata"
        env = dict(os.environ, PLAYER_ENERGY_READY=str(folder / "ready"),
                   PLAYER_ENERGY_PASSES=str(metadata), PLAYER_RENDER_STATS=str(stats),
                   PLAYER_ENERGY_QUALITY="efficient")
        for key in ("PLAYER_ENERGY_OPTIONS", "PLAYER_ENERGY_START", "PLAYER_ENERGY_LARGE_SURFACE",
                    "PLAYER_ENERGY_CAPTURE_DIR", "PLAYER_QT_SOFTWARE_VIDEO", "PLAYER_QT_STALL_LOG"):
            env.pop(key, None)
        flags = (["--smoke-test", "--energy-benchmark"] if swift
                 else ["--benchmark", str(args.seconds + 2)])
        log = folder / "log"
        with log.open("w") as stream:
            proc = subprocess.Popen([args.swift if swift else args.qt, "--headless", *flags, args.fixture],
                                    env=env, stdout=stream, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 20
            while not (stats.exists() if swift else "BENCH_READY" in log.read_text()):
                if proc.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError("Benchmark did not become ready. " + log.read_text()[-500:])
                time.sleep(.05)
            if swift:
                detail = json.loads(metadata.read_text())
                if "2240, 1440" not in detail["surface"] or detail["hwdec"] != "videotoolbox":
                    raise RuntimeError(f"Unexpected Swift setup {detail}")
                first = json.loads(stats.read_text())
            elif "QSize(2240, 1440) decoder videotoolbox efficient" not in log.read_text():
                raise RuntimeError("Unexpected Qt setup. " + log.read_text()[-500:])
            start, cpu, rss = usage(proc.pid)
            time.sleep(args.seconds)
            end, final_cpu, final_rss = usage(proc.pid)
            if swift:
                last = json.loads(stats.read_text())
                span = (last["uptimeNanoseconds"] - first["uptimeNanoseconds"]) / 1e9
                if span < args.seconds - 2:
                    raise RuntimeError("Incomplete Swift statistics")
                fps = (last["newFrames"] - first["newFrames"]) / span
                drops = [last[k] - first[k] for k in ("droppedFrames", "decoderDroppedFrames")]
            else:
                if proc.wait(timeout=8) != 0:
                    raise RuntimeError("Qt benchmark failed. " + log.read_text()[-500:])
                result = re.search(r"fps ([\d.]+) dropped (\d+) decoder_dropped (\d+)", log.read_text())
                if result is None:
                    raise RuntimeError("Incomplete Qt statistics")
                fps = float(result[1])
                drops = [int(result[2]), int(result[3])]
            return dict(app="Swift" if swift else "Qt", cpu_percent=round(100 * (final_cpu - cpu) / (end - start), 2),
                        rss_mib=round(final_rss / 1024, 1), fps=round(fps, 2),
                        render_drops=drops[0], decoder_drops=drops[1])
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=4)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("swift", "qt", "fixture"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--seconds", type=int, default=20)
    parser.add_argument("--pairs", type=int, default=3)
    args = parser.parse_args()
    if not 5 <= args.seconds <= 3598 or args.pairs < 1:
        parser.error("Provide a sample of 5 to 3598 seconds and at least one pair")
    for pair in range(args.pairs):
        for swift in (pair % 2 == 0, pair % 2 != 0):
            print(json.dumps(run(args, swift)), flush=True)
