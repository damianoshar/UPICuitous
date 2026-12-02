#!/usr/bin/env python3
"""Regenerate the README screenshots from the built app.

The app has a headless `--screenshot` mode: it builds its own window offscreen
and writes the image - no window is shown, nothing is captured from the
desktop and no focus is taken - so the whole set can be regenerated on a
machine that is busy with something else.

This script writes the demo piece the screenshots show (a page with arcs for
every material, and a synthesized sample slot), runs the app for each image
and copies the results into docs/screenshots/.

Usage:
    python Tools/make_readme_screenshots.py [--exe PATH] [--out DIR]

The default exe is the Debug standalone the build script produces. Run the
gate first, so the exe and the sources agree.
"""

import argparse
import base64
import json
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_EXE = ROOT / "Builds" / "VisualStudio2026" / "x64" / "Debug" / "App" / "UPICuitous.exe"
DEFAULT_OUT = ROOT / "docs" / "screenshots"


# --------------------------------------------------------------------------
# The demo piece
# --------------------------------------------------------------------------

SAMPLE_RATE = 44100
SAMPLE_SECONDS = 1.6
SAMPLE_REF = 261.63          # middle C: the slot's unity point


def plucked_string(freq=SAMPLE_REF, seconds=SAMPLE_SECONDS, rate=SAMPLE_RATE):
    """A synthesized take: a plucked string, the harmonics decaying at
    different rates. It reads as a real material in the waveform view."""
    frames = int(rate * seconds)
    partials = [(n, 1.0 / (n ** 1.4), 2.2 + 0.9 * n) for n in range(1, 9)]
    out = []
    for i in range(frames):
        t = i / rate
        v = 0.0
        for n, amp, decay in partials:
            v += amp * math.exp(-t * decay) * math.sin(2.0 * math.pi * freq * n * t)
        # a short attack noise, so the take has a real transient
        if t < 0.01:
            v += 0.25 * math.exp(-t * 400.0) * math.sin(2.0 * math.pi * 3100.0 * t)
        out.append(v)
    peak = max(abs(v) for v in out) or 1.0
    return [0.85 * v / peak for v in out]


def sample_slot():
    pcm = b"".join(struct.pack("<h", round(v * 32767.0)) for v in plucked_string())
    return {
        "id": 1,
        "name": "upic_demo",
        "sampleRate": SAMPLE_RATE,
        "ref": SAMPLE_REF,
        "level": 1.0,
        "gain": 1.0,
        "loopStart": 0,
        "loopEnd": 0,
        "fadeIn": 0.0,
        "fadeOut": 0.0,
        "channels": 1,
        "frames": len(pcm) // 2,
        "data": base64.b64encode(pcm).decode("ascii"),
    }


def arc(arc_id, wave, env, points, mode=0, intensity=0.8, **extra):
    a = {
        "id": arc_id,
        "waveformId": wave,
        "envelopeId": env,
        "intensity": intensity,
        "muted": False,
        "mode": mode,
        "points": [{"t": t, "f": f} for t, f in points],
    }
    a.update(extra)
    return a


def demo_piece():
    duration = 30.0
    arcs = [
        # the oscillator layer (the Osc tab)
        arc(1, 0, 0, [(0.0, 130.81), (7.5, 196.00), (15.0, 261.63),
                      (22.5, 196.00), (30.0, 130.81)]),
        arc(2, 0, 1, [(0.0, 261.63), (30.0, 1046.50)]),
        arc(3, 1, 1, [(0.0, 1046.50), (30.0, 523.25)]),
        arc(4, 2, 1, [(4.0, 392.00), (16.0, 659.25), (30.0, 440.00)]),
        arc(5, 3, 2, [(0.0, 65.41), (30.0, 65.41)]),
        arc(6, 3, 4, [(0.0, 130.81), (30.0, 261.63)]),
        # the sample layer (the Sample tab): the slot at 0.25x - 4x, with
        # real curves - the grid reads the ratio, so the sweep is visible
        arc(7, 0, 0, [(0.0, 130.81), (8.0, 261.63), (16.0, 523.25),
                      (24.0, 261.63), (30.0, 130.81)],
            mode=1, sampleId=1, refFreq=SAMPLE_REF),
        arc(8, 0, 1, [(0.0, 1046.50), (10.0, 1046.50), (20.0, 659.25),
                      (30.0, 523.25)],
            mode=1, sampleId=1, refFreq=SAMPLE_REF),
        arc(9, 0, 2, [(0.0, 65.41), (10.0, 98.00), (20.0, 130.81),
                      (30.0, 65.41)],
            mode=1, sampleId=1, refFreq=SAMPLE_REF),
        arc(10, 0, 3, [(4.0, 261.63), (12.0, 392.00), (20.0, 523.25),
                       (28.0, 261.63)],
             mode=1, sampleId=1, refFreq=SAMPLE_REF),
        # the live layer (the Live tab)
        arc(11, 0, 0, [(10.0, 1046.50), (30.0, 1046.50)], mode=2, refFreq=SAMPLE_REF),
        arc(12, 0, 1, [(10.0, 261.63), (30.0, 261.63)], mode=2, refFreq=SAMPLE_REF),
        # the PM layer (the PM tab)
        arc(13, 1, 1, [(2.0, 330.00), (28.0, 330.00)], mode=3, pmRatio=2.0,
            pmIndex=1.2),
        arc(14, 1, 2, [(6.0, 660.00), (26.0, 220.00)], mode=3, pmRatio=1.5,
            pmIndex=0.8),
    ]
    return {
        "app": "UPICuitous",
        "version": 1,
        "master": 0.8,
        "currentPage": 0,
        "seqPages": False,
        "recordPressure": False,
        "scrubAudition": True,
        "muteWhileDragging": True,
        "dragSmoothMs": 20,
        "scrubGrainMs": 20,
        "sampleGrainMs": 40,
        "liveGrainMs": 40,
        "sieveOn": False,
        "sieveM": 12,
        "samplePitchMode": 0,
        "livePitchMode": 0,
        "sieveR": [0],
        "stickiness": 1.0,
        "timeGrid": 0.0,
        "samples": [sample_slot()],
        "pages": [
            {
                "duration": duration,
                "nextArcId": len(arcs) + 1,
                "arcs": arcs,
            }
        ],
    }


# --------------------------------------------------------------------------
# The shots
# --------------------------------------------------------------------------

SHOTS = [
    # (file, tab, hints, playhead)
    ("upicuitous-overview.png", "Osc", "off", None),
    ("upicuitous-sample-arcs.png", "Sample", "off", None),
    ("upicuitous-scrub-audition.png", "Sample", "off", 18.0),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=DEFAULT_EXE)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()

    if not args.exe.exists():
        sys.exit(f"the app is not built: {args.exe}")

    args.out.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="upic_readme_") as tmp:
        piece = Path(tmp) / "readme-demo.upic.json"
        piece.write_text(json.dumps(demo_piece()), encoding="utf-8")
        print(f"demo piece: {piece} ({piece.stat().st_size} bytes)")

        for name, tab, hints, playhead in SHOTS:
            target = args.out / name
            cmd = [str(args.exe), "--screenshot", str(piece), str(target),
                   tab, "1.25", hints]
            if playhead is not None:
                cmd.append(str(playhead))
            print("running:", " ".join(cmd))
            result = subprocess.run(cmd, capture_output=True, text=True)
            if result.returncode != 0 or not target.exists():
                sys.exit(f"{name}: the app returned {result.returncode}\n"
                         f"{result.stdout}\n{result.stderr}")
            print(f"  -> {target} ({target.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
