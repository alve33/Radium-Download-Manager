#!/usr/bin/env python3
"""Repeatable Lightness Measurement Harness for Radium Download Manager (Phase 7).

Actually measures (Windows):
  1. Binary sizes (radium.exe, radium-cli.exe, radium-nmh.exe, N_m3u8DL-RE.exe)
  2. Cold CLI responsiveness (radium-cli.exe --help median latency over 3 runs)
  3. Idle GUI process metrics (launches radium.exe, samples WorkingSet64 / PrivateMemorySize64 / CPU after 2.5s, terminates cleanly)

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


def measure_gui_idle() -> dict[str, float | int | str | None]:
    exe = RELEASE_DIR / "radium.exe"
    if not exe.exists() or sys.platform != "win32":
        return {"status": "skipped", "working_set_mib": None, "private_bytes_mib": None, "cpu_ms": None}
    proc = subprocess.Popen(
        [str(exe)],
        cwd=str(RELEASE_DIR),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        time.sleep(2.5)
        if proc.poll() is not None:
            return {"status": f"exited_early_{proc.returncode}", "working_set_mib": None, "private_bytes_mib": None, "cpu_ms": None}
        ps_cmd = (
            f"$p = Get-Process -Id {proc.pid} -ErrorAction SilentlyContinue; "
            "if ($p) { @{ ws=$p.WorkingSet64; priv=$p.PrivateMemorySize64; cpu=$p.CPU } | ConvertTo-Json -Compress }"
        )
        res = subprocess.run(
            ["powershell", "-NoProfile", "-Command", ps_cmd],
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
        )
        raw = res.stdout.strip()
        if not raw:
            return {"status": "no_sample", "working_set_mib": None, "private_bytes_mib": None, "cpu_ms": None}
        data = json.loads(raw)
        return {
            "status": "measured",
            "working_set_mib": round(data["ws"] / (1024 * 1024), 2),
            "private_bytes_mib": round(data["priv"] / (1024 * 1024), 2),
            "cpu_ms": round((data.get("cpu") or 0.0) * 1000.0, 2),
        }
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=pathlib.Path, default=None)
    args = ap.parse_args()

    sizes = measure_binaries()
    cli_ms = measure_cli_cold_ms()
    gui_idle = measure_gui_idle()

    report = {
        "timestamp_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "binary_sizes_bytes": sizes,
        "binary_sizes_total_mib": round(sum(sizes.values()) / (1024 * 1024), 2),
        "radium_cli_cold_median_ms": cli_ms,
        "gui_idle": gui_idle,
    }
    text = json.dumps(report, indent=2) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
