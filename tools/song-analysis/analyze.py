#!/usr/bin/env python3
"""Photon song analysis: extracts as much structure as practical from an audio
file, for AI show generation and for Photon's song data.

    analyze.py SONG.flac --out SONG.json [--device mps|cpu] [--cache DIR]
               [--no-tags] [--save-stems]

Pipeline (each stage is independent; a failing stage is recorded in
"warnings" and the rest still run):
  1. Load audio (soundfile: WAV/FLAC/AIFF/OGG/MP3).
  2. Stems with Demucs (htdemucs): drums, bass, other, vocals.
  3. Beats and downbeats with Beat This!.
  4. Feature tracks at FEATURE_RATE Hz, using the ids Photon already knows
     (level, low, mid, high, vocal, bass, kick, hihat) plus drums, other,
     brightness, onsets.
  5. Per-bar summary (energy, stems, brightness, onset density, vocals).
  6. Sections: novelty on bar-synchronous features -> boundaries snapped to
     bars/phrases -> repetition clusters (A, B, ...) -> a functional guess
     (intro, verse, chorus, build, drop, breakdown, bridge, solo, outro).
  7. Events from rules on the stems: pause, build, drop, drum-fill,
     drum-solo, where the vocals, drums and bass play, impact.
  8. Sound tags with PANNs (AudioSet): clapping, brass, cheering, drum roll,
     and so on, merged into timed events.

Output JSON is versioned ("format": "photon-song-analysis", "version": 1).
"""

import argparse
import csv
import hashlib
import json
import os
import sys
import time
import urllib.request
import warnings as pywarnings
from pathlib import Path

import numpy as np

pywarnings.filterwarnings("ignore")

FORMAT_VERSION = 1
FEATURE_RATE = 50          # Hz, feature tracks
DEMUCS_MODEL = "htdemucs"
BEAT_CHECKPOINT = "final0"
BEAT_MIRROR = "safe-models/beat-this-final0"

PANNS_LABELS_URL = "http://storage.googleapis.com/us_audioset/youtube_corpus/v1/csv/class_labels_indices.csv"
PANNS_CHECKPOINT_URL = "https://zenodo.org/record/3987831/files/Cnn14_mAP%3D0.431.pth?download=1"

# AudioSet classes worth reporting as show events -> Photon event type.
TAG_CLASSES = {
    "Clapping": "clap",
    "Applause": "clap",
    "Hands": "clap",
    "Cheering": "crowd",
    "Crowd": "crowd",
    "Brass instrument": "horn",
    "Trumpet": "horn",
    "Trombone": "horn",
    "French horn": "horn",
    "Saxophone": "sax",
    "Drum roll": "drum-roll",
    "Whistling": "whistle",
    "Synthesizer": "synth",
    "Guitar": "guitar",
    "Electric guitar": "guitar",
    "Piano": "piano",
    "Organ": "organ",
    "Hammond organ": "organ",
    "Choir": "choir",
    "Scratching (performance technique)": "scratch",
}


def log(msg):
    print(f"[analyze] {msg}", file=sys.stderr, flush=True)


# ---------------------------------------------------------------- helpers

def frame_rms(x, sr, rate=FEATURE_RATE):
    """RMS per FEATURE_RATE frame of a mono signal."""
    hop = int(round(sr / rate))
    n = len(x) // hop
    if n == 0:
        return np.zeros(0, dtype=np.float32)
    x = x[: n * hop].reshape(n, hop)
    return np.sqrt(np.mean(x * x, axis=1)).astype(np.float32)


def normalize(track, pct=99.0):
    """Scale to 0..1 by a high percentile, so one spike doesn't flatten it."""
    if len(track) == 0:
        return track
    top = np.percentile(track, pct)
    if top <= 1e-9:
        return np.zeros_like(track)
    return np.clip(track / top, 0.0, 1.0).astype(np.float32)


def smooth(track, frames):
    if frames <= 1 or len(track) == 0:
        return track
    kernel = np.ones(frames, dtype=np.float32) / frames
    return np.convolve(track, kernel, mode="same").astype(np.float32)


def band_rms(x, sr, lo, hi, rate=FEATURE_RATE):
    """RMS of a frequency band per frame, via STFT."""
    import librosa
    hop = int(round(sr / rate))
    spec = np.abs(librosa.stft(x, n_fft=2048, hop_length=hop))
    freqs = librosa.fft_frequencies(sr=sr, n_fft=2048)
    sel = (freqs >= lo) & (freqs < hi)
    if not np.any(sel):
        return np.zeros(spec.shape[1], dtype=np.float32)
    return np.sqrt(np.mean(spec[sel] ** 2, axis=0)).astype(np.float32)


def fit(track, n):
    """Pad/trim a track to n frames."""
    if len(track) >= n:
        return track[:n]
    return np.pad(track, (0, n - len(track)))


def file_key(path):
    st = os.stat(path)
    return hashlib.sha1(f"{os.path.abspath(path)}|{st.st_size}|{st.st_mtime}".encode()).hexdigest()[:16]


def download(url, dest):
    dest = Path(dest)
    if dest.exists() and dest.stat().st_size > 0:
        return dest
    dest.parent.mkdir(parents=True, exist_ok=True)
    log(f"downloading {url} -> {dest}")
    tmp = dest.with_suffix(dest.suffix + ".part")
    with urllib.request.urlopen(url) as r, open(tmp, "wb") as f:
        while True:
            chunk = r.read(1 << 20)
            if not chunk:
                break
            f.write(chunk)
    tmp.rename(dest)
    return dest


# ---------------------------------------------------------------- stages

def load_audio(path):
    import soundfile as sf
    audio, sr = sf.read(path, dtype="float32", always_2d=True)   # (n, ch)
    audio = audio.T                                                # (ch, n)
    if audio.shape[0] == 1:
        audio = np.repeat(audio, 2, axis=0)
    return audio[:2], sr


def separate_stems(audio, sr, device, cache_dir, key):
    """Demucs stems as {name: (2, n) float32} at the model's rate."""
    import torch
    from demucs.pretrained import get_model
    from demucs.apply import apply_model
    import soxr

    model = get_model(DEMUCS_MODEL)
    model.eval()
    target_sr = model.samplerate

    cache = Path(cache_dir) / f"{key}-stems.npz" if cache_dir else None
    if cache and cache.exists():
        log("stems: cached")
        data = np.load(cache)
        return {k: data[k] for k in data.files}, target_sr

    wav = audio if sr == target_sr else soxr.resample(audio.T, sr, target_sr).T.astype(np.float32)
    mix = torch.from_numpy(np.ascontiguousarray(wav))
    ref = mix.mean(0)
    mean, std = ref.mean(), ref.std() + 1e-8
    mix = (mix - mean) / std

    def run(dev):
        # shifts=1 offsets the audio by a random amount; seeded, the same
        # song separates the same way every time, so analyses compare.
        import random
        random.seed(0)
        torch.manual_seed(0)
        with torch.no_grad():
            return apply_model(model, mix[None], device=dev, shifts=1, split=True, overlap=0.25, progress=False)[0]

    try:
        out = run(device)
    except Exception as e:   # some ops aren't on MPS on every torch build
        if device == "cpu":
            raise
        log(f"stems: {device} failed ({e}); retrying on cpu")
        out = run("cpu")
    out = out * std + mean
    stems = {name: out[i].cpu().numpy().astype(np.float32) for i, name in enumerate(model.sources)}
    if cache:
        cache.parent.mkdir(parents=True, exist_ok=True)
        np.savez_compressed(cache, **stems)
    return stems, target_sr


def beat_tracker(device):
    """Beat This! with the final0 weights: the authors' checkpoint server
    first, else the safetensors mirror on the Hugging Face hub (same weights
    and config; safetensors can't carry code)."""
    from beat_this.inference import Audio2Beats
    try:
        return Audio2Beats(checkpoint_path=BEAT_CHECKPOINT, device=device, dbn=False)
    except ValueError as e:
        log(f"beats: checkpoint server unavailable ({e}); using {BEAT_MIRROR}")
    from huggingface_hub import hf_hub_download
    from safetensors.torch import load_file
    a2b = Audio2Beats(checkpoint_path=None, device=device, dbn=False)
    # The mirror leaves out the rotary-embedding frequency buffers, which the
    # model computes itself on construction; anything else missing is an error.
    result = a2b.model.load_state_dict(load_file(hf_hub_download(BEAT_MIRROR, "model.safetensors")), strict=False)
    missing = [k for k in result.missing_keys if not k.endswith("rotary_embed.freqs")]
    if missing or result.unexpected_keys:
        raise RuntimeError(f"beat mirror weights don't match: missing {missing}, unexpected {result.unexpected_keys}")
    a2b.model.to(device).eval()
    return a2b


def detect_beats(mono, sr, device):
    try:
        beats, downbeats = beat_tracker(device)(mono, sr)
    except Exception as e:
        if device == "cpu":
            raise
        log(f"beats: {device} failed ({e}); retrying on cpu")
        beats, downbeats = beat_tracker("cpu")(mono, sr)
    return clean_beats(np.asarray(beats, dtype=np.float64)), np.asarray(downbeats, dtype=np.float64)


def clean_beats(beats, window=8):
    """Removes the tracker's extra beats and fills in missed ones. In quiet,
    drumless stretches it can double-time for a few beats; bars are every
    per_bar-th beat, so four extra beats shift every later bar by one and the
    sections land a bar early. Each kept beat is the one nearest a period
    after the last, the period being the median gap of the nearby beats (so
    live, drifting tempos are followed)."""
    if len(beats) < 3:
        return beats
    gaps = np.diff(beats)
    out = [beats[0]]
    i = 1
    while i < len(beats):
        t = out[-1]
        k = int(np.searchsorted(beats, t))
        p = float(np.median(gaps[max(0, k - window): k + window]))
        cand = [j for j in range(i, len(beats)) if t + 0.5 * p < beats[j] <= t + 1.5 * p]
        if cand:
            j = min(cand, key=lambda j: abs(beats[j] - (t + p)))
            out.append(beats[j])
            i = j + 1
        elif beats[i] <= t + 0.5 * p:
            i += 1
        else:
            out.append(t + p)
    return np.asarray(out, dtype=np.float64)


def beat_grid(beats, downbeats, duration):
    """bpm, beats-per-bar and the bar start times (downbeats, extended to the
    song's ends when the tracker found none there)."""
    bpm = 0.0
    if len(beats) > 1:
        # A line through the beat times, not the median gap: beats are
        # quantized to the tracker's 50 fps frames, so gaps come in
        # 20 ms steps (171 bpm reads as 166.7 by median).
        idx = np.arange(len(beats))
        gaps = np.diff(beats)
        steady = np.abs(gaps - np.median(gaps)) < 0.25 * np.median(gaps)
        keep = np.concatenate([[True], steady])   # drop beats after tracker hiccups
        slope = np.polyfit(idx[keep], beats[keep], 1)[0] if keep.sum() > 2 else np.median(gaps)
        bpm = 60.0 / float(slope)
    per_bar = 4
    if len(downbeats) > 1:
        counts = [int(np.sum((beats >= a) & (beats < b))) for a, b in zip(downbeats[:-1], downbeats[1:])]
        counts = [c for c in counts if c > 0]
        if counts:
            per_bar = int(np.bincount(counts).argmax())
    # The tracker's downbeats wander (stray one- and two-beat bars), so bars
    # are every per_bar-th beat from the one phase that agrees with the most
    # detected downbeats - songs that change metre are rare enough to ignore.
    if not len(beats):
        return bpm, per_bar, np.zeros(0)
    phase = 0
    if len(downbeats):
        nearest = np.array([np.argmin(np.abs(beats - d)) for d in downbeats])
        phase = int(np.bincount(nearest % per_bar, minlength=per_bar).argmax())
    return bpm, per_bar, beats[phase::per_bar].astype(np.float64)


def feature_tracks(audio, sr, stems, stem_sr):
    """Photon-compatible feature tracks (0..1) at FEATURE_RATE."""
    import librosa
    mono = audio.mean(0)
    n = int(len(mono) / sr * FEATURE_RATE)
    tracks = {}
    tracks["level"] = normalize(fit(frame_rms(mono, sr), n))
    tracks["low"] = normalize(fit(band_rms(mono, sr, 20, 250), n))
    tracks["mid"] = normalize(fit(band_rms(mono, sr, 250, 4000), n))
    tracks["high"] = normalize(fit(band_rms(mono, sr, 4000, 16000), n))

    hop = int(round(sr / FEATURE_RATE))
    centroid = librosa.feature.spectral_centroid(y=mono, sr=sr, hop_length=hop)[0]
    tracks["brightness"] = normalize(fit(centroid.astype(np.float32), n))
    onset = librosa.onset.onset_strength(y=mono, sr=sr, hop_length=hop)
    tracks["onsets"] = normalize(fit(onset.astype(np.float32), n))

    if stems:
        names = {"drums": "drums", "bass": "bass", "other": "other", "vocals": "vocal"}
        for src, track_id in names.items():
            if src in stems:
                tracks[track_id] = normalize(fit(frame_rms(stems[src].mean(0), stem_sr), n))
        if "drums" in stems:
            drums = stems["drums"].mean(0)
            tracks["kick"] = normalize(fit(band_rms(drums, stem_sr, 30, 150), n))
            tracks["hihat"] = normalize(fit(band_rms(drums, stem_sr, 6000, 16000), n))
            d_onset = librosa.onset.onset_strength(y=drums, sr=stem_sr, hop_length=int(round(stem_sr / FEATURE_RATE)))
            tracks["drumOnsets"] = normalize(fit(d_onset.astype(np.float32), n))
    return tracks


def bar_summary(bars, duration, tracks):
    """One row per bar: start/end and the mean of each track over it."""
    rows = []
    edges = list(bars) + [duration]
    for i in range(len(bars)):
        a, b = edges[i], edges[i + 1]
        if b <= a:
            continue
        i0, i1 = int(a * FEATURE_RATE), max(int(b * FEATURE_RATE), int(a * FEATURE_RATE) + 1)
        row = {"index": i, "start": round(a, 3), "end": round(b, 3)}
        for name, t in tracks.items():
            seg = t[i0:i1]
            row[name] = round(float(seg.mean()), 3) if len(seg) else 0.0
        rows.append(row)
    return rows


# Stems whose comings and goings mark structure, with the gap (in bars) that
# counts as the stem dropping out. Shorter dips are part of a riff (a synth
# bass resting every 8th bar) or a breath between lines; a one-bar stop of the
# whole band is reported separately as a dropout.
ACTIVITY_STEMS = {"drums": 2, "bass": 2, "vocal": 4}


def stem_activity(bars_rows, key, min_gap, ratio=0.45, quiet=0.3):
    """Per-bar on/off for a stem: on above ratio x its song-wide 90th
    percentile, with off runs shorter than min_gap bars closed up and on
    runs of a single bar dropped (bleed, a lone shout). An off run in the
    middle of the song must also really go quiet (its mean under quiet x the
    90th percentile): a stem that only dips is still playing, just softer -
    an upright bass in an old mix wanders in and out of its separated stem."""
    values = np.array([r.get(key, 0.0) for r in bars_rows])
    if not len(values):
        return np.zeros(0, dtype=bool)
    top = np.percentile(values, 90)
    active = values > ratio * top if top > 0.05 else np.zeros(len(values), dtype=bool)

    def runs(mask, state):
        out, i = [], 0
        while i < len(mask):
            if mask[i] == state:
                j = i
                while j < len(mask) and mask[j] == state:
                    j += 1
                out.append((i, j))
                i = j
            else:
                i += 1
        return out

    for a, b in runs(active, False):
        if 0 < a and b < len(active) and (b - a < min_gap or values[a:b].mean() > quiet * top):
            active[a:b] = True
    for a, b in runs(active, True):
        if b - a < 2 and 0 < a and b < len(active):
            active[a:b] = False
    return active


def bar_feature_matrix(audio, sr, stems, stem_sr, bars, duration, bars_rows):
    """Bar-synchronous features for structure: chroma (harmony), MFCC
    (timbre) and the stem/band energies (arrangement), each column z-scored
    over the song and each group weighted equally, so drums or bass coming in
    counts as much as a chord change."""
    import librosa
    mono = audio.mean(0)
    harmonic = mono
    if stems and all(k in stems for k in ("bass", "other", "vocals")):
        h = (stems["bass"] + stems["other"] + stems["vocals"]).mean(0)
        harmonic = h if stem_sr == sr else librosa.resample(h, orig_sr=stem_sr, target_sr=sr)
    hop = 512
    chroma = librosa.feature.chroma_cqt(y=harmonic[: len(mono)], sr=sr, hop_length=hop)
    mfcc = librosa.feature.mfcc(y=mono, sr=sr, n_mfcc=13, hop_length=hop)
    frames = librosa.time_to_frames(np.append(bars, duration), sr=sr, hop_length=hop)
    keys = [k for k in ("level", "low", "high", "brightness", "drums", "bass", "vocal", "other", "kick", "hihat")
            if bars_rows and k in bars_rows[0]]
    groups = [[], [], []]
    for i in range(len(bars)):
        a, b = frames[i], max(frames[i + 1], frames[i] + 1)
        c = chroma[:, a:b].mean(axis=1)
        groups[0].append(c / (np.linalg.norm(c) + 1e-9))
        groups[1].append(mfcc[1:, a:b].mean(axis=1))
        row = bars_rows[i] if i < len(bars_rows) else {}
        groups[2].append([row.get(k, 0.0) for k in keys])
    out = []
    for g in groups:
        g = np.asarray(g, dtype=np.float64)
        if g.size == 0 or g.shape[1] == 0:
            continue
        g = (g - g.mean(axis=0)) / (g.std(axis=0) + 1e-6)
        out.append(g / np.sqrt(g.shape[1]))
    return np.concatenate(out, axis=1)


def novelty_curve(features, half):
    """Checkerboard-kernel novelty (Foote) on a distance-based bar
    self-similarity matrix, comparing `half` bars either side."""
    n = len(features)
    d2 = np.sum((features[:, None, :] - features[None, :, :]) ** 2, axis=2)
    ssm = np.exp(-d2 / (np.median(d2[d2 > 0]) + 1e-9)) if np.any(d2 > 0) else np.ones((n, n))
    sign = np.ones((2 * half, 2 * half))
    sign[:half, half:] = -1
    sign[half:, :half] = -1
    kernel = sign * np.outer(np.hanning(2 * half + 2)[1:-1], np.hanning(2 * half + 2)[1:-1])
    padded = np.pad(ssm, half, mode="edge")
    nov = np.array([np.sum(padded[i: i + 2 * half, i: i + 2 * half] * kernel) for i in range(n)])
    nov = np.maximum(nov, 0)
    return nov / (nov.max() + 1e-9)


def segment_bars(features, activity, per_phrase=4, min_bars=4):
    """Section boundaries (bar indices). Evidence per bar: novelty at two
    scales (2 and 4 bars either side) plus stems switching on or off, boosted
    on 4- and 8-bar phrase lines. Peaks are taken strongest first, at least
    min_bars apart."""
    n = len(features)
    if n < 2 * min_bars:
        return [0, n]
    score = 0.5 * novelty_curve(features, 2) + novelty_curve(features, 4)
    for active in activity.values():
        if len(active) == n:
            change = np.zeros(n)
            change[1:] = active[1:] != active[:-1]
            score += 0.5 * change
    # A one-bar dropout right before a phrase line (bar 31 bass out, then
    # everything at bar 32) belongs to the phrase line: move it over.
    for i in range(1, n - 1):
        if (i + 1) % per_phrase == 0 and score[i] > score[i + 1]:
            score[i + 1], score[i] = score[i], score[i + 1] * 0.5
    phrase = np.array([1.5 if i % (2 * per_phrase) == 0 else 1.25 if i % per_phrase == 0 else 0.8 for i in range(n)])
    score = score * phrase
    threshold = np.median(score) + 0.5 * np.std(score)
    bounds = [0]
    for i in np.argsort(-score):
        if score[i] < threshold:
            break
        if min_bars <= i <= n - min_bars and all(abs(i - b) >= min_bars for b in bounds):
            bounds.append(int(i))
    return sorted(set(bounds + [n]))


def cluster_segments(features, bounds, factor=0.55):
    """Letters per segment: each segment joins the closest earlier letter if
    its mean feature vector is within factor x the median distance between
    all segment means, else starts a new letter."""
    means = np.array([features[a:b].mean(axis=0) for a, b in zip(bounds[:-1], bounds[1:])])
    if len(means) < 2:
        return ["A"] * len(means)
    dist = np.linalg.norm(means[:, None, :] - means[None, :, :], axis=2)
    limit = factor * np.median(dist[np.triu_indices(len(means), 1)])
    labels = []
    for i in range(len(means)):
        best = None
        for j in range(i):
            if dist[i, j] <= limit and (best is None or dist[i, j] < dist[i, best]):
                best = j
        labels.append(labels[best] if best is not None else (max(labels) + 1 if labels else 0))
    return [chr(ord("A") + (l % 26)) for l in labels]


def merge_pairs(bounds, letters, max_bars=8):
    """A riff whose two halves differ (A B A B) gets cut every half. Pairs
    that repeat back to back become one token, and so does every later
    occurrence of a known pair, e.g. the riff coming back as an interlude."""
    lengths = [b - a for a, b in zip(bounds[:-1], bounds[1:])]
    pairs = set()
    for i in range(len(letters) - 3):
        if (letters[i] != letters[i + 1] and letters[i] == letters[i + 2] and letters[i + 1] == letters[i + 3]
                and max(lengths[i: i + 4]) <= max_bars):
            pairs.add((letters[i], letters[i + 1]))
    if not pairs:
        return bounds, letters
    out_b, out_t, i = [bounds[0]], [], 0
    while i < len(letters):
        if i + 1 < len(letters) and (letters[i], letters[i + 1]) in pairs:
            out_t.append(letters[i] + letters[i + 1])
            out_b.append(bounds[i + 2])
            i += 2
        else:
            out_t.append(letters[i])
            out_b.append(bounds[i + 1])
            i += 1
    # Back to single letters, in order of first appearance.
    names = {}
    for t in out_t:
        names.setdefault(t, chr(ord("A") + len(names) % 26))
    return out_b, [names[t] for t in out_t]


def merge_repeats(bounds, letters, max_bars=16):
    """Neighbouring segments with the same letter are one part split by the
    novelty peaks (lines of a verse); join them up to max_bars."""
    out_b, out_l = [bounds[0]], []
    for i, letter in enumerate(letters):
        end = bounds[i + 1]
        if out_l and out_l[-1] == letter and end - out_b[-2] <= max_bars:
            out_b[-1] = end
        else:
            out_b.append(end)
            out_l.append(letter)
    return out_b, out_l


def guess_sections(bars_rows, bounds, letters, activity):
    """Segments -> sections with a functional type guess from relative
    energy, repetition and which stems are playing."""
    sections = []
    e = np.array([np.mean([r.get("level", 0) for r in bars_rows[a:b]]) for a, b in zip(bounds[:-1], bounds[1:])])
    if not len(e):
        return sections
    e_rank = (e - e.min()) / (np.ptp(e) + 1e-9)
    counts = {l: letters.count(l) for l in set(letters)}
    # The repeated letter with the most energy is the chorus candidate - unless
    # there's only one repeated part (a 12-bar blues), which has no chorus.
    repeated = [l for l in counts if counts[l] > 1]
    chorus_letter = None
    if repeated and len(counts) > 1:
        chorus_letter = max(repeated, key=lambda l: np.mean([e[i] for i, x in enumerate(letters) if x == l]))

    def share(key, a, b):
        act = activity.get(key)
        return float(np.mean(act[a:b])) if act is not None and len(act) >= b else 0.0

    last = len(bounds) - 2
    for i, (a, b) in enumerate(zip(bounds[:-1], bounds[1:])):
        rows = bars_rows[a:b]
        if not rows:
            continue
        drums, bass, vocal = share("drums", a, b), share("bass", a, b), share("vocal", a, b)
        letter = letters[i]
        half = max(1, len(rows) // 2)
        rising = np.mean([r["level"] for r in rows[half:]]) - np.mean([r["level"] for r in rows[:half]]) > 0.04
        next_up = i < last and e[i + 1] - e[i] > 0.05
        if i == 0 and (e_rank[i] < 0.5 or drums < 0.5):
            kind = "intro"
        elif i == last and (e_rank[i] < 0.5 or drums < 0.5):
            kind = "outro"
        elif letter == chorus_letter and e_rank[i] >= 0.5:
            kind = "chorus" if vocal >= 0.3 else "instrumental"   # no vocal: a post-chorus / dance break
        elif rising and next_up:
            kind = "build"
        elif drums < 0.3 and e_rank[i] < 0.6:
            kind = "breakdown"
        elif vocal < 0.3:
            kind = "solo" if counts[letter] == 1 else "instrumental"
        elif counts[letter] > 1:
            kind = "verse"
        else:
            kind = "bridge"
        sections.append({
            "start": round(rows[0]["start"], 3), "end": round(rows[-1]["end"], 3),
            "bars": [a, b - 1], "type": kind, "label": letter,
            "energy": round(float(e[i]), 3), "relativeEnergy": round(float(e_rank[i]), 3),
            "vocals": round(vocal, 2), "drums": round(drums, 2), "bass": round(bass, 2),
        })
    return sections


def beat_means(track, beats):
    """A feature track's mean over each beat (len(beats) - 1 values)."""
    if track is None or len(beats) < 2:
        return np.zeros(0)
    frames = np.clip(np.round(beats * FEATURE_RATE).astype(int), 0, len(track) - 1)
    return np.array([track[a: max(b, a + 1)].mean() for a, b in zip(frames[:-1], frames[1:])])


def vocal_spans(vocal, beats, per_bar, min_rest_bars=2, min_beats=4):
    """Where the singing is, as (first beat, beat after the last) pairs. By
    the beat rather than the bar, so an entry on a pickup is timed where it
    is sung. Rests shorter than min_rest_bars are the breaths between lines
    and don't end a span; spans under min_beats (a lone shout, bleed) are
    dropped."""
    v = beat_means(vocal, beats)
    if not len(v):
        return []
    top = np.percentile(v, 90)
    if top <= 0.05:
        return []
    on = v > 0.45 * top
    spans, i = [], 0
    while i < len(on):
        if on[i]:
            j = i
            while j < len(on) and on[j]:
                j += 1
            if spans and i - spans[-1][1] < min_rest_bars * per_bar:
                spans[-1][1] = j
            else:
                spans.append([i, j])
            i = j
        else:
            i += 1
    return [(a, b) for a, b in spans if b - a >= min_beats]


def impacts(tracks, beats, per_bar, max_per_minute=4):
    """A big drum hit with a crash that the drums then leave room for:
    nothing from them for the next few beats - the hit before the band stops
    for a pickup into the chorus, the last hit of the song. A hit inside a
    running groove isn't one however hard it lands; the groove's next beat
    takes the edge off it. Nor is the drums just stopping, without the crash.
    Of a quick run of hits, the one with the crash. None is a fine answer."""
    drums, cymbals = tracks.get("drums"), tracks.get("hihat")
    if drums is None or cymbals is None or len(beats) < 2:
        return []
    n = len(drums)
    beat_len = float(np.median(np.diff(beats)))
    half = max(1, int(0.07 * FEATURE_RATE))   # a hit is the loudest frame this close around it
    found = []
    for p in range(2 * FEATURE_RATE, n):
        # Each drum hit at its peak, which can be off the beat (a push).
        hit = float(drums[p])
        if hit < 0.6 or hit < drums[max(0, p - half): p + half + 1].max():
            continue
        a, b = p + int(1.5 * beat_len * FEATURE_RATE), p + int(6 * beat_len * FEATURE_RATE)
        if a >= n:
            continue
        after = float(drums[a: min(b, n)].max())
        crash = float(cymbals[p: p + int(0.4 * FEATURE_RATE)].mean())
        ride = float(cymbals[p - 2 * FEATURE_RATE: p - half].mean())
        if after < 0.15 and crash >= max(0.25, 2.2 * ride):
            t = p / FEATURE_RATE
            if found and t - found[-1][1] <= beat_len:
                if crash <= found[-1][2]:
                    continue
                found.pop()
            found.append((hit - after, t, crash))
    budget = max(1, int(max_per_minute * (beats[-1] - beats[0]) / 60.0))
    taken = []
    for score, t, _ in sorted(found, reverse=True):
        if len(taken) >= budget:
            break
        if all(abs(t - u) >= beat_len * 2 * per_bar for u, _ in taken):
            taken.append((t, score))
    return [{"type": "impact", "time": round(float(t), 3), "duration": 0.0,
             "confidence": round(float(min(1.0, score)), 2)} for t, score in sorted(taken)]


def pickup(drums, start, bar_len):
    """Where drums coming in on a bar really start: a fill or pickup in the
    silent bar before it, else the bar itself."""
    if drums is None:
        return start
    a, b = int(round((start - bar_len) * FEATURE_RATE)), int(round(start * FEATURE_RATE))
    if a < 0 or b > len(drums):
        return start
    hits = np.nonzero(drums[a:b] >= 0.3)[0]
    if not len(hits) or (hits[0] > 0 and drums[a: a + hits[0]].max() >= 0.15) or hits[0] == 0:
        return start
    return round((a + int(hits[0])) / FEATURE_RATE, 3)


def rule_events(tracks, bars_rows, sections, beats, bpm, activity, per_bar=4):
    """Pauses, stem in/out, drops, builds, fills, drum solos, impacts."""
    events = []
    beat_len = 60.0 / bpm if bpm > 0 else 0.5
    level = tracks.get("level", np.zeros(0))
    n = len(level)
    t = np.arange(n) / FEATURE_RATE

    # Pause: near-silence for at least a beat, away from the song's ends.
    if n:
        quiet = smooth(level, 3) < max(0.04, 0.08 * float(np.median(level)))
        i = 0
        while i < n:
            if quiet[i]:
                j = i
                while j < n and quiet[j]:
                    j += 1
                dur = (j - i) / FEATURE_RATE
                if dur >= beat_len and t[i] > 2.0 and t[min(j, n - 1)] < t[-1] - 2.0:
                    events.append({"type": "pause", "time": round(t[i], 3), "duration": round(dur, 3), "confidence": 0.9})
                i = j
            else:
                i += 1

    nb = len(bars_rows)
    if not nb:
        return events
    bar_level = np.array([r.get("level", 0) for r in bars_rows])
    spread = float(np.percentile(bar_level, 90) - np.percentile(bar_level, 10)) or 1e-3
    # What a build raises: loudness, the "other" stem (risers, synths), hats, brightness.
    intensity = np.mean([[r.get(k, 0) for k in ("level", "other", "hihat", "brightness")] for r in bars_rows], axis=1)

    # Where each stem plays, as spans ("vocals", "drums", "bass"); one there
    # from the top starts at 0, one playing to the end ends with the song.
    # Vocals are timed by the beat (see vocal_spans); drums and bass by the
    # bar, though drums coming in on a pickup are timed from its first hit.
    bar_len = float(np.median([r["end"] - r["start"] for r in bars_rows]))
    song_end = float(bars_rows[-1]["end"])
    for a, b in vocal_spans(tracks.get("vocal"), beats, per_bar):
        start = float(beats[a]) if a > 0 else 0.0
        end = float(beats[b]) if b < len(beats) - 1 else song_end
        events.append({"type": "vocals", "time": round(start, 3), "duration": round(end - start, 3), "confidence": 0.8})
    for key, active in activity.items():
        if key not in ("drums", "bass"):
            continue
        i = 0
        while i < nb:
            if active[i]:
                j = i
                while j < nb and active[j]:
                    j += 1
                start = bars_rows[i]["start"] if i > 0 else 0.0
                if key == "drums" and i > 0:
                    start = pickup(tracks.get("drums"), start, bar_len)
                end = bars_rows[j]["start"] if j < nb else song_end
                events.append({"type": key, "time": round(float(start), 3), "duration": round(float(end - start), 3),
                               "confidence": 0.8})
                i = j
            else:
                i += 1

    # Drop: the drums come back after at least four bars away, into a
    # part at least as loud as the song's middle. Loudness alone misses these
    # on a compressed modern master, where the level barely moves. Build: the
    # climb in intensity leading into it. (Bass alone is too unreliable: an
    # upright bass in an old mix flickers in and out of the stem.)
    drop_bars = set()
    median_level = float(np.median(bar_level))
    for key in ("drums",):
        active = activity.get(key)
        if active is None:
            continue
        for i in range(4, nb):
            if active[i] and not active[i - 4: i].any():
                before = bar_level[i - 4: i]
                after = bar_level[i: i + 4]
                gain = float(after.mean() - before.mean()) / spread
                if after.mean() >= median_level * 0.95 and gain > -0.1 and not any(abs(i - d) <= 1 for d in drop_bars):
                    drop_bars.add(i)
                    events.append({"type": "drop", "time": bars_rows[i]["start"], "duration": 0.0,
                                   "confidence": round(float(np.clip(0.6 + gain, 0.3, 1.0)), 2)})
    # Drop: the bass comes back on a section's first bar after two or more
    # bars away, and the music gets clearly louder than it was without it.
    section_starts = {sec["bars"][0] for sec in sections}
    bass = activity.get("bass")
    if bass is not None:
        for i in range(3, nb):
            if bass[i] and not bass[i - 2: i].any() and bass[: i - 2].any() \
                    and any(abs(i - b) <= 1 for b in section_starts) \
                    and bar_level[i: i + 4].mean() >= max(0.8 * median_level, 1.15 * bar_level[i - 2: i].mean()) \
                    and not any(abs(i - d) <= 1 for d in drop_bars):
                drop_bars.add(i)
                events.append({"type": "drop", "time": bars_rows[i]["start"], "duration": 0.0, "confidence": 0.6})

    # Dropout: a bar or two where the whole mix falls well below the bars
    # around it (the stop before a chorus), lasting until it's back. The bar
    # the music returns on is a drop when it comes back at full strength.
    dropout_bars = set()
    for i in range(2, nb - 2):
        around = np.concatenate([bar_level[max(0, i - 4): i], bar_level[i + 1: i + 5]])
        ref = float(np.median(around))
        if bar_level[i] < 0.6 * ref and bar_level[i - 1] >= 0.6 * ref:
            j = i
            while j < nb and j - i < 2 and bar_level[j] < 0.6 * ref:
                j += 1
            # The return can lag the stop by a bar (a fill or riser in between).
            back = next((k for k in (j, j + 1) if k < nb and bar_level[k] >= 0.85 * ref), None)
            end = bars_rows[back]["start"] if back is not None else bars_rows[j - 1]["end"]
            dropout_bars.add(i)
            events.append({"type": "dropout", "time": bars_rows[i]["start"],
                           "duration": round(end - bars_rows[i]["start"], 3),
                           "confidence": round(float(min(1.0, 1.0 - bar_level[i] / ref + 0.25)), 2)})
            if back is not None and not any(abs(back - d) <= 1 for d in drop_bars):
                drop_bars.add(back)
                events.append({"type": "drop", "time": bars_rows[back]["start"], "duration": 0.0,
                               "confidence": round(float(min(1.0, 0.5 + (ref - bar_level[i]) / ref)), 2)})
    # Dropout too: drums and bass stopping together for one to four bars
    # while the rest plays on, which barely moves the level.
    drums = activity.get("drums")
    if drums is not None and bass is not None:
        for i in range(1, nb):
            if drums[i - 1] and bass[i - 1] and not drums[i] and not bass[i] \
                    and not any(abs(i - d) <= 1 for d in dropout_bars):
                back = next((k for k in range(i + 1, min(nb, i + 5)) if drums[k] or bass[k]), None)
                if back is not None:
                    dropout_bars.add(i)
                    events.append({"type": "dropout", "time": bars_rows[i]["start"],
                                   "duration": round(bars_rows[back]["start"] - bars_rows[i]["start"], 3), "confidence": 0.7})

    for d in sorted(drop_bars):
        lo = max(0, d - 8)
        if d - lo < 3:
            continue
        window = intensity[lo:d]
        start = lo + int(np.argmin(window[:-1]))
        peak = float(window[start - lo:].max())
        rise = (peak - float(intensity[start])) / (float(np.ptp(intensity)) or 1e-3)
        if d - start >= 2 and rise > 0.2:
            events.append({"type": "build", "time": bars_rows[start]["start"],
                           "duration": round(bars_rows[d]["start"] - bars_rows[start]["start"], 3),
                           "confidence": round(min(1.0, rise * 2), 2)})

    # Drum fill: a busy last bar before a section change.
    onsets = [r.get("drumOnsets", r.get("onsets", 0)) for r in bars_rows]
    median_onsets = float(np.median(onsets))
    for k in range(1, len(sections)):
        b = sections[k - 1]["bars"][1]
        if 0 <= b < nb and median_onsets > 0 and onsets[b] > 1.4 * median_onsets:
            row = bars_rows[b]
            events.append({"type": "drum-fill", "time": row["start"], "duration": round(row["end"] - row["start"], 3),
                           "confidence": round(min(1.0, onsets[b] / (2.0 * median_onsets)), 2)})

    # Drum solo: drums carry the bar while vocals and the rest sit low.
    run = []
    for r in bars_rows:
        if r.get("drums", 0) > 0.45 and r.get("vocal", 0) < 0.12 and r.get("other", 0) < 0.25 and r.get("bass", 0) < 0.35:
            run.append(r)
        else:
            if len(run) >= 2:
                events.append({"type": "drum-solo", "time": run[0]["start"], "duration": round(run[-1]["end"] - run[0]["start"], 3), "confidence": 0.7})
            run = []
    if len(run) >= 2:
        events.append({"type": "drum-solo", "time": run[0]["start"], "duration": round(run[-1]["end"] - run[0]["start"], 3), "confidence": 0.7})

    events += impacts(tracks, beats, per_bar)
    return events


def tag_sections(sections, events, min_share=0.25):
    """Instruments heard in each section: tag types covering at least
    min_share of it, most-covered first."""
    for sec in sections:
        length = sec["end"] - sec["start"]
        cover = {}
        for ev in events:
            if not ev.get("source", "").startswith("panns"):
                continue
            overlap = min(sec["end"], ev["time"] + ev["duration"]) - max(sec["start"], ev["time"])
            if overlap > 0:
                cover[ev["type"]] = cover.get(ev["type"], 0.0) + overlap
        sec["instruments"] = [k for k, v in sorted(cover.items(), key=lambda kv: -kv[1]) if length > 0 and v / length >= min_share]


def tag_sounds(audio, sr, stems, stem_sr, device, window=2.0, hop=1.0, threshold=0.25):
    """PANNs AudioSet tags over sliding windows on the mix (and the 'other'
    stem, where horns and synths stand out), merged into timed events."""
    home = Path.home() / "panns_data"
    download(PANNS_LABELS_URL, home / "class_labels_indices.csv")
    ckpt = download(PANNS_CHECKPOINT_URL, home / "Cnn14_mAP=0.431.pth")
    import torch
    from panns_inference import AudioTagging
    from panns_inference.config import labels
    import soxr

    dev = "cuda" if device == "cuda" else "cpu"   # PANNs only knows cuda/cpu
    tagger = AudioTagging(checkpoint_path=str(ckpt), device=dev)
    wanted = {i: TAG_CLASSES[l] for i, l in enumerate(labels) if l in TAG_CLASSES}

    def windows(signal, rate):
        y = soxr.resample(signal, rate, 32000).astype(np.float32)
        win, step = int(window * 32000), int(hop * 32000)
        starts = list(range(0, max(1, len(y) - win + 1), step))
        batch = np.stack([np.pad(y[s: s + win], (0, max(0, win - len(y[s: s + win])))) for s in starts])
        out = []
        for i in range(0, len(batch), 32):
            clip, _ = tagger.inference(batch[i: i + 32])
            out.append(clip)
        return np.asarray(starts) / 32000.0, np.concatenate(out)

    sources = [("mix", audio.mean(0), sr)]
    if stems and "other" in stems:
        sources.append(("other", stems["other"].mean(0), stem_sr))

    hits = {}   # type -> list of (start, end, confidence, source)
    for name, signal, rate in sources:
        starts, probs = windows(signal, rate)
        for idx, kind in wanted.items():
            p = probs[:, idx]
            for s, conf in zip(starts, p):
                if conf >= threshold:
                    hits.setdefault(kind, []).append((s, s + window, float(conf), name))

    # Overlapping windows of one type merge into a single timed event.
    out = []
    merged = []
    for kind, spans in hits.items():
        spans.sort()
        cur = None
        for s, e, c, src in spans:
            if cur and s <= cur["end"]:
                cur["end"] = max(cur["end"], e)
                cur["confidence"] = max(cur["confidence"], c)
                if src not in cur["sources"]:
                    cur["sources"].append(src)
            else:
                if cur:
                    merged.append(cur)
                cur = {"type": kind, "start": s, "end": e, "confidence": c, "sources": [src]}
        if cur:
            merged.append(cur)
    for m in merged:
        out.append({"type": m["type"], "time": round(m["start"], 3), "duration": round(m["end"] - m["start"], 3),
                    "confidence": round(m["confidence"], 2), "source": "panns:" + "+".join(m["sources"])})
    return out


# ---------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("audio")
    ap.add_argument("--out", default=None, help="analysis JSON to write (required unless --stems-only)")
    ap.add_argument("--device", default=None, help="mps, cuda or cpu (default: best available)")
    ap.add_argument("--cache", default=None, help="directory to cache stems in")
    ap.add_argument("--no-tags", action="store_true", help="skip PANNs sound tagging")
    ap.add_argument("--save-stems", default=None, help="directory to write stem FLACs to")
    ap.add_argument("--stems-only", action="store_true", help="only separate and save the stems (with --save-stems)")
    args = ap.parse_args()
    if not args.out and not (args.stems_only and args.save_stems):
        ap.error("--out is required (or --stems-only with --save-stems)")

    import torch
    device = args.device or ("mps" if torch.backends.mps.is_available() else "cuda" if torch.cuda.is_available() else "cpu")
    timings, warn = {}, []
    t0 = time.time()

    audio, sr = load_audio(args.audio)
    duration = audio.shape[1] / sr
    mono = audio.mean(0)
    log(f"loaded {args.audio}: {duration:.1f}s @ {sr} Hz, device {device}")

    stems, stem_sr = None, sr
    t = time.time()
    try:
        stems, stem_sr = separate_stems(audio, sr, device, args.cache, file_key(args.audio))
        if args.save_stems:
            import soundfile as sf
            Path(args.save_stems).mkdir(parents=True, exist_ok=True)
            for name, s in stems.items():
                sf.write(str(Path(args.save_stems) / f"{name}.flac"), s.T, stem_sr)
            log(f"stems: saved to {args.save_stems}")
    except Exception as e:
        warn.append(f"stems failed: {e}")
        log(warn[-1])
        if args.stems_only:
            sys.exit(1)
    if args.stems_only:
        return
    timings["stems"] = round(time.time() - t, 1)

    t = time.time()
    beats, downbeats = np.zeros(0), np.zeros(0)
    try:
        beats, downbeats = detect_beats(mono, sr, device)
    except Exception as e:
        warn.append(f"beats failed: {e}")
        log(warn[-1])
    bpm, per_bar, bars = beat_grid(beats, downbeats, duration)
    timings["beats"] = round(time.time() - t, 1)
    log(f"beats: {len(beats)} beats, {len(bars)} bars, {bpm:.1f} bpm, {per_bar}/bar")

    t = time.time()
    tracks = feature_tracks(audio, sr, stems, stem_sr)
    timings["features"] = round(time.time() - t, 1)

    bars_rows = bar_summary(bars, duration, tracks) if len(bars) else []
    activity = {k: stem_activity(bars_rows, k, gap) for k, gap in ACTIVITY_STEMS.items() if bars_rows and k in bars_rows[0]}

    t = time.time()
    sections = []
    try:
        if len(bars) >= 8:
            feats = bar_feature_matrix(audio, sr, stems, stem_sr, bars, duration, bars_rows)
            bounds = segment_bars(feats, activity, per_phrase=per_bar)
            letters = cluster_segments(feats, bounds)
            bounds, letters = merge_pairs(bounds, letters)
            bounds, letters = merge_repeats(bounds, letters)
            sections = guess_sections(bars_rows, bounds, letters, activity)
    except Exception as e:
        warn.append(f"sections failed: {e}")
        log(warn[-1])
    timings["sections"] = round(time.time() - t, 1)

    events = []
    try:
        events += rule_events(tracks, bars_rows, sections, beats, bpm, activity, per_bar)
    except Exception as e:
        warn.append(f"rule events failed: {e}")
        log(warn[-1])

    t = time.time()
    if not args.no_tags:
        try:
            events += tag_sounds(audio, sr, stems, stem_sr, device)
        except Exception as e:
            warn.append(f"sound tags failed: {e}")
            log(warn[-1])
    timings["tags"] = round(time.time() - t, 1)
    tag_sections(sections, events)
    events.sort(key=lambda e: e["time"])

    result = {
        "format": "photon-song-analysis",
        "version": FORMAT_VERSION,
        "source": os.path.abspath(args.audio),
        "duration": round(duration, 3),
        "tempo": {"bpm": round(bpm, 2), "beatsPerBar": per_bar},
        "beats": [round(float(b), 4) for b in beats],
        "downbeats": [round(float(b), 4) for b in downbeats],
        "sections": sections,
        "events": events,
        "bars": bars_rows,
        "features": {
            "rate": FEATURE_RATE,
            "tracks": {k: [round(float(x), 3) for x in v] for k, v in tracks.items()},
        },
        "analysis": {
            "stems": DEMUCS_MODEL if stems else None,
            "beats": f"beat_this:{BEAT_CHECKPOINT}",
            "tags": None if args.no_tags else "panns:Cnn14",
            "device": device,
            "timings": timings,
            "totalSeconds": round(time.time() - t0, 1),
            "warnings": warn,
        },
    }
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    with open(args.out, "w") as f:
        json.dump(result, f)
    log(f"wrote {args.out}: {len(sections)} sections, {len(events)} events in {result['analysis']['totalSeconds']}s")


if __name__ == "__main__":
    main()
