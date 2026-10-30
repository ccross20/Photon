#!/usr/bin/env python3
"""Scores analyze.py against hand-annotated songs.

Each annotations/<song>.json is a notation exported from Photon (Export
Notation...). For each one the song is analysed (cached in annotations/.runs/
unless --fresh) and its moments are matched to the annotated ones of the same
type, within --tolerance seconds. Prints, per type, what was found, missed
and extra, and the times of each miss and extra so they can be listened to.

    .venv/bin/python evaluate.py [annotations/song.json ...] [--types impact vocal-in] [--fresh]
"""
import argparse
import json
import os
import subprocess
import sys
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))

# Moments from the sound tagger, which listens a second at a time: scored
# with --tag-tolerance.
TAG_TYPES = {"clap", "crowd", "horn", "sax", "drum-roll", "whistle", "synth", "guitar",
             "piano", "organ", "choir", "scratch"}


def run_analysis(annotation_path, audio, fresh):
    runs = os.path.join(HERE, "annotations", ".runs")
    os.makedirs(runs, exist_ok=True)
    out = os.path.join(runs, os.path.basename(annotation_path))
    if fresh or not os.path.exists(out) or os.path.getmtime(out) < os.path.getmtime(os.path.join(HERE, "analyze.py")):
        subprocess.run([sys.executable, os.path.join(HERE, "analyze.py"), audio, "--out", out],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(out) as f:
        return json.load(f)


# Stems are spans ("vocals" from in to out); older notation had in/out
# moments. Both are scored as the moments - where it comes in, where it goes out.
STEM_SPANS = {"vocals": "vocal", "drums": "drums", "bass": "bass"}


def stem_points(events, duration):
    out = []
    for e in events:
        base = STEM_SPANS.get(e["type"])
        if base is None:
            out.append(e)
            continue
        if e["time"] > 1e-3:
            out.append({"type": f"{base}-in", "time": e["time"]})
        end = e["time"] + e.get("duration", 0.0)
        if end < duration - 0.01:
            out.append({"type": f"{base}-out", "time": end})
    return out


def find_moved(path, folders):
    name = os.path.basename(path)
    for folder in folders:
        for root, _, files in os.walk(os.path.expanduser(folder)):
            if name in files:
                return os.path.join(root, name)
    return None


def match(truth, found, tolerance):
    """Greedy nearest matching of two sorted time lists: (pairs, missed, extra)."""
    pairs, used = [], set()
    for t in truth:
        best = min((j for j in range(len(found)) if j not in used and abs(found[j] - t) <= tolerance),
                   key=lambda j: abs(found[j] - t), default=None)
        if best is not None:
            used.add(best)
            pairs.append((t, found[best]))
    matched_truth = {p[0] for p in pairs}
    return pairs, [t for t in truth if t not in matched_truth], [found[j] for j in range(len(found)) if j not in used]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("files", nargs="*")
    ap.add_argument("--types", nargs="*", help="only these moment types")
    ap.add_argument("--tolerance", type=float, default=0.25, help="seconds")
    ap.add_argument("--tag-tolerance", type=float, default=1.5, help="seconds, for tagged sounds (guitar, horn...)")
    ap.add_argument("--fresh", action="store_true", help="re-run the analysis even when cached")
    ap.add_argument("--audio-dir", nargs="*", default=[],
                    help="folders to look in (by file name, recursively) for a song moved since it was annotated")
    args = ap.parse_args()

    files = args.files or sorted(os.path.join(HERE, "annotations", f)
                                 for f in os.listdir(os.path.join(HERE, "annotations")) if f.endswith(".json"))
    totals = defaultdict(lambda: [0, 0, 0])
    for path in files:
        with open(path) as f:
            truth = json.load(f)
        audio = truth.get("source", "")
        if not os.path.isfile(audio):
            audio = find_moved(audio, args.audio_dir) or audio
        if not os.path.isfile(audio):
            print(f"{os.path.basename(path)}: audio not found ({audio!r}), skipped")
            continue
        result = run_analysis(path, audio, args.fresh)
        duration = result.get("duration") or truth.get("duration") or 0.0
        truth["events"] = stem_points(truth["events"], duration)
        result["events"] = stem_points(result["events"], duration)
        print(f"\n== {os.path.basename(path)}")
        # Section boundaries (where one section ends and the next starts).
        if not args.types or "sections" in args.types:
            want = sorted(s["start"] for s in truth["sections"][1:])
            got = sorted(s["start"] for s in result["sections"][1:])
            pairs, missed, extra = match(want, got, args.tolerance)
            t = totals["(sections)"]
            t[0] += len(pairs); t[1] += len(missed); t[2] += len(extra)
            line = f"  {'(sections)':12s} found {len(pairs):3d}  missed {len(missed):3d}  extra {len(extra):3d}"
            if missed:
                line += "  | missed " + " ".join(f"{x:.2f}" for x in missed)
            if extra:
                line += "  | extra " + " ".join(f"{x:.2f}" for x in extra)
            print(line)
        types = sorted({e["type"] for e in truth["events"]} | {e["type"] for e in result["events"]})
        for kind in types:
            if args.types and kind not in args.types:
                continue
            want = sorted(e["time"] for e in truth["events"] if e["type"] == kind)
            got = sorted(e["time"] for e in result["events"] if e["type"] == kind)
            pairs, missed, extra = match(want, got, args.tag_tolerance if kind in TAG_TYPES else args.tolerance)
            t = totals[kind]
            t[0] += len(pairs); t[1] += len(missed); t[2] += len(extra)
            line = f"  {kind:12s} found {len(pairs):3d}  missed {len(missed):3d}  extra {len(extra):3d}"
            if missed:
                line += "  | missed " + " ".join(f"{x:.2f}" for x in missed)
            if extra:
                line += "  | extra " + " ".join(f"{x:.2f}" for x in extra)
            print(line)

    print("\n== all songs")
    for kind, (hit, miss, extra) in sorted(totals.items()):
        recall = hit / (hit + miss) if hit + miss else 1.0
        precision = hit / (hit + extra) if hit + extra else 1.0
        print(f"  {kind:12s} recall {recall:5.0%}  precision {precision:5.0%}  ({hit} found, {miss} missed, {extra} extra)")


if __name__ == "__main__":
    main()
