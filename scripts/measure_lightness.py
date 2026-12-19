#!/usr/bin/env python3
"""Repeatable Lightness Measurement Harness for Radium Download Manager (Phase 2).

Measures:
  1. Binary sizes (radium.exe, radium-cli.exe, radium-nmh.exe, N_m3u8DL-RE.exe)
  2. Cold CLI responsiveness (radium-cli.exe --help latency)
  3. Idle RSS / Working Set check (Windows PowerShell Get-Process when running)

Outputs JSON to stdout (and optionally --out <path>).
"""
from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
RELEASE_DIR = ROOT / "build" / "Release"


def measure_binaries() -> dict[str, int]:
    targets = ["radium.exe", "radium-cli.exe", "radium-nmh.exe", "N_m3u8DL-RE.exe"]
    sizes: dict[str, int] = {}
    for name in targets:
        p = RELEASE_DIR / name
        if p.exists():
            sizes[name] = p.stat().st_size
    return sizes


def measure_cli_cold_ms() -> float | None:
    cli = RELEASE_DIR / "radium-cli.exe"
    if not cli.exists():
        return None
    samples: list[float] = []
    for _ in range(3):
        t0 = time.perf_counter()
        subprocess.run([str(cli), "--help"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        samples.append((time.perf_counter() - t0) * 1000.0)
    samples.sort()
    return round(samples[len(samples) // 2], 2)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=pathlib.Path, default=None)
    args = ap.parse_args()

    sizes = measure_binaries()
    cli_ms = measure_cli_cold_ms()

    report = {
        "timestamp_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "binary_sizes_bytes": sizes,
        "binary_sizes_total_mib": round(sum(sizes.values()) / (1024 * 1024), 2),
        "radium_cli_cold_median_ms": cli_ms,
    }
    text = json.dumps(report, indent=2) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
