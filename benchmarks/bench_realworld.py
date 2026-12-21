#!/usr/bin/env python3
"""Real-world HTTPS (TLS 1.3) benchmark for Radium Download Manager.

Compares 8 vs 128 concurrent connections against a real public CDN / mirror
over HTTPS instead of a local 127.0.0.1 loopback server.

Reports per-run and aggregate statistics:
  - Throughput (MB/s): Mean, Median, Sample Std Dev, IQR
  - Wall-clock transfer time (s)
  - Peak RSS RAM (MB)
  - Average CPU (%) and Total CPU-Seconds (Avg CPU % / 100 * Time)
"""

from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

try:
    import psutil
except ImportError:
    psutil = None  # type: ignore[assignment]

DEFAULT_URL = "https://nbg1-speed.hetzner.com/1GB.bin"
FALLBACK_URLS = [
    "https://nbg1-speed.hetzner.com/1GB.bin",
    "https://ash-speed.hetzner.com/1GB.bin",
    "https://fsn1-speed.hetzner.com/1GB.bin",
]

REPO_ROOT = Path(__file__).resolve().parent.parent
CANDIDATE_EXES = [
    REPO_ROOT / "build" / "win-x64" / "Release" / "radium.exe",
    REPO_ROOT / "build" / "Release" / "radium.exe",
    REPO_ROOT / "dist" / "radium.exe",
    REPO_ROOT / "dist" / "Radium.exe",
]


def find_radium_exe(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if not p.is_file():
            raise FileNotFoundError(f"Radium executable not found: {p}")
        return p
    for cand in CANDIDATE_EXES:
        if cand.is_file():
            return cand
    found = shutil.which("radium.exe") or shutil.which("radium")
    if found:
        return Path(found)
    raise FileNotFoundError(
        "Could not locate radium.exe. Pass --exe <path-to-radium.exe>."
    )


def probe_remote_file(url: str, timeout: int = 15) -> dict[str, Any]:
    """Send HEAD (with Range fallback) to inspect Content-Length & Range support."""
    headers = {"User-Agent": "Radium-RealWorld-Bench/1.0"}
    req = urllib.request.Request(url, method="HEAD", headers=headers)
    content_length: int | None = None
    accept_ranges = ""
    final_url = url
    status = 0

    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            status = resp.status
            final_url = resp.geturl()
            cl = resp.headers.get("Content-Length")
            if cl and cl.isdigit():
                content_length = int(cl)
            accept_ranges = (resp.headers.get("Accept-Ranges") or "").lower()
    except urllib.error.HTTPError as exc:
        status = exc.code

    if content_length is None or accept_ranges != "bytes":
        r_headers = {**headers, "Range": "bytes=0-0"}
        r_req = urllib.request.Request(url, method="GET", headers=r_headers)
        with urllib.request.urlopen(r_req, timeout=timeout) as resp:
            status = resp.status
            final_url = resp.geturl()
            cr = resp.headers.get("Content-Range", "")
            if "/" in cr:
                total = cr.rsplit("/", 1)[-1].strip()
                if total.isdigit():
                    content_length = int(total)
            accept_ranges = "bytes" if status == 206 else accept_ranges

    return {
        "url": final_url,
        "status": status,
        "content_length": content_length,
        "accept_ranges": accept_ranges == "bytes",
    }


def quantile(sorted_vals: list[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    idx = (len(sorted_vals) - 1) * p
    lo = math.floor(idx)
    hi = math.ceil(idx)
    return sorted_vals[lo] + (sorted_vals[hi] - sorted_vals[lo]) * (idx - lo)


def summarize(values: list[float]) -> dict[str, float]:
    if not values:
        return {"mean": 0.0, "median": 0.0, "stdev": 0.0, "iqr": 0.0, "q1": 0.0, "q3": 0.0}
    s = sorted(values)
    q1 = quantile(s, 0.25)
    q3 = quantile(s, 0.75)
    return {
        "mean": statistics.mean(values),
        "median": statistics.median(values),
        "stdev": statistics.stdev(values) if len(values) > 1 else 0.0,
        "iqr": q3 - q1,
        "q1": q1,
        "q3": q3,
    }


def find_completed_file(out_dir: Path, expected_size: int | None) -> Path | None:
    if not out_dir.exists():
        return None
    for f in out_dir.iterdir():
        if not f.is_file():
            continue
        if f.name.endswith((".part", ".tmp", ".crdownload", ".radium", ".radpart.json")):
            continue
        size = f.stat().st_size
        if size == 0:
            continue
        if expected_size is None or size == expected_size:
            return f
    return None


def run_single(
    exe: Path,
    url: str,
    connections: int,
    expected_size: int | None,
    work_dir: Path,
    timeout_s: int,
    sample_interval: float,
    keep_files: bool,
) -> dict[str, Any]:
    out_dir = work_dir / f"conn_{connections}_{int(time.time() * 1000)}"
    out_dir.mkdir(parents=True, exist_ok=True)
    db_path = out_dir / "bench.db"

    cmd = [
        str(exe),
        "--download", url,
        "--db", str(db_path),
        "--out", str(out_dir),
        "--connections", str(connections),
    ]

    t0 = time.monotonic()
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    cpu_samples: list[float] = []
    ram_samples: list[float] = []
    p_obj = None
    if psutil is not None:
        try:
            p_obj = psutil.Process(proc.pid)
            p_obj.cpu_percent(interval=None)
        except Exception:
            p_obj = None

    timed_out = False
    while proc.poll() is None:
        elapsed = time.monotonic() - t0
        if elapsed > timeout_s:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
            timed_out = True
            break

        if p_obj is not None:
            try:
                cpu = p_obj.cpu_percent(interval=None)
                rss_mb = p_obj.memory_info().rss / (1024 * 1024)
                for child in p_obj.children(recursive=True):
                    try:
                        cpu += child.cpu_percent(interval=None)
                        rss_mb += child.memory_info().rss / (1024 * 1024)
                    except (psutil.NoSuchProcess, psutil.AccessDenied):
                        pass
                cpu_samples.append(cpu)
                ram_samples.append(rss_mb)
            except (psutil.NoSuchProcess, psutil.AccessDenied):
                pass

        time.sleep(sample_interval)

    elapsed = max(0.001, time.monotonic() - t0)
    exit_code = proc.returncode
    completed = find_completed_file(out_dir, expected_size)
    actual_bytes = completed.stat().st_size if completed else 0

    avg_cpu = statistics.mean(cpu_samples) if cpu_samples else 0.0
    peak_ram_mb = max(ram_samples) if ram_samples else 0.0
    cpu_seconds = (avg_cpu / 100.0) * elapsed
    speed_mbs = (actual_bytes / (1024 * 1024)) / elapsed if actual_bytes > 0 else 0.0

    if not keep_files:
        shutil.rmtree(out_dir, ignore_errors=True)

    return {
        "connections": connections,
        "exit_code": exit_code,
        "timed_out": timed_out,
        "success": (not timed_out and exit_code == 0 and completed is not None),
        "bytes": actual_bytes,
        "time_s": round(elapsed, 3),
        "speed_mbs": round(speed_mbs, 2),
        "peak_ram_mb": round(peak_ram_mb, 2),
        "avg_cpu_pct": round(avg_cpu, 1),
        "cpu_seconds": round(cpu_seconds, 2),
    }


def render_markdown(
    url: str,
    probe: dict[str, Any],
    results_by_conn: dict[int, list[dict[str, Any]]],
) -> str:
    size_gib = (probe["content_length"] / (1024 ** 3)) if probe.get("content_length") else 0.0
    lines = [
        "# Real-World HTTPS Benchmark (TLS 1.3)",
        "",
        f"- **URL:** `{url}`",
        f"- **File Size:** {size_gib:.2f} GiB ({probe.get('content_length') or 'unknown'} bytes)",
        f"- **HTTP Range (`206 Partial Content`):** {'Yes' if probe.get('accept_ranges') else 'No'}",
        "",
        "| Connections | Round | Speed (MB/s) | Time (s) | Peak RAM (MB) | Avg CPU % | CPU-Seconds | Status |",
        "| :---: | :---: | ---: | ---: | ---: | ---: | ---: | :---: |",
    ]
    for conn, runs in sorted(results_by_conn.items()):
        for idx, r in enumerate(runs, 1):
            status = "OK" if r["success"] else ("TIMEOUT" if r["timed_out"] else f"ERR({r['exit_code']})")
            lines.append(
                f"| {conn} | {idx} | {r['speed_mbs']:.2f} | {r['time_s']:.2f} | "
                f"{r['peak_ram_mb']:.2f} | {r['avg_cpu_pct']:.1f} | {r['cpu_seconds']:.2f} | {status} |"
            )

    lines.extend([
        "",
        "## Summary (Mean / Median / Std Dev / IQR)",
        "",
        "| Connections | Metric | Mean | Median | Std Dev | IQR (Q3−Q1) |",
        "| :---: | :--- | ---: | ---: | ---: | ---: |",
    ])
    for conn, runs in sorted(results_by_conn.items()):
        ok = [r for r in runs if r["success"]]
        if not ok:
            lines.append(f"| {conn} | *(no successful runs)* | - | - | - | - |")
            continue
        for label, key in [
            ("Speed (MB/s)", "speed_mbs"),
            ("Time (s)", "time_s"),
            ("Peak RAM (MB)", "peak_ram_mb"),
            ("Avg CPU %", "avg_cpu_pct"),
            ("Total CPU-s", "cpu_seconds"),
        ]:
            s = summarize([float(r[key]) for r in ok])
            lines.append(
                f"| {conn} | {label} | {s['mean']:.2f} | {s['median']:.2f} | "
                f"{s['stdev']:.2f} | {s['iqr']:.2f} |"
            )
    return "\n".join(lines) + "\n"


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="Real-world HTTPS (TLS 1.3) benchmark comparing connection counts for Radium."
    )
    p.add_argument(
        "--url",
        default=DEFAULT_URL,
        help="Public HTTPS URL supporting Range requests (e.g. Hetzner 1GB/10GB mirror or GitHub Release).",
    )
    p.add_argument("--exe", default=None, help="Path to radium.exe (auto-detected if omitted).")
    p.add_argument(
        "--connections",
        nargs="+",
        type=int,
        default=[8, 128],
        help="Connection counts to compare (default: 8 128).",
    )
    p.add_argument("--rounds", type=int, default=3, help="Number of paired alternating rounds (default: 3).")
    p.add_argument("--timeout", type=int, default=900, help="Per-run timeout in seconds (default: 900).")
    p.add_argument("--sample-interval", type=float, default=0.25, help="psutil sampling interval (default: 0.25s).")
    p.add_argument("--out-dir", default=None, help="Directory for temporary downloads (default: temp dir).")
    p.add_argument("--keep-files", action="store_true", help="Do not delete downloaded files after each run.")
    p.add_argument("--json-out", default=None, help="Optional path to save raw JSON results.")
    p.add_argument("--md-out", default=None, help="Optional path to save Markdown report.")
    p.add_argument("--dry-run", action="store_true", help="Only probe URL & verify executable, do not download.")
    return p.parse_args()


def main() -> int:
    args = parse_args()
    if psutil is None:
        print("[WARN] psutil is not installed; CPU/RAM metrics will be reported as 0. Install via `pip install psutil`.", file=sys.stderr)

    if not args.url.lower().startswith("https://"):
        print("[ERROR] bench_realworld.py requires an https:// URL (TLS 1.3).", file=sys.stderr)
        return 2

    print(f"[PROBE] Inspecting {args.url} ...", flush=True)
    try:
        probe = probe_remote_file(args.url)
    except Exception as exc:
        print(f"[ERROR] Remote probe failed: {exc}", file=sys.stderr)
        return 1

    print(
        f"[PROBE] status={probe['status']} size={probe.get('content_length')} "
        f"accept_ranges={probe.get('accept_ranges')}",
        flush=True,
    )
    if not probe.get("accept_ranges"):
        print("[WARN] Server did not confirm Accept-Ranges: bytes; multi-connection scaling may fall back to 1.", file=sys.stderr)

    if args.dry_run:
        try:
            exe = find_radium_exe(args.exe)
            print(f"[DRY-RUN] Radium executable: {exe}")
        except FileNotFoundError as exc:
            print(f"[DRY-RUN] {exc}")
        return 0

    exe = find_radium_exe(args.exe)
    print(f"[EXE] {exe}", flush=True)

    temp_root = Path(args.out_dir) if args.out_dir else Path(tempfile.mkdtemp(prefix="radium_realworld_"))
    temp_root.mkdir(parents=True, exist_ok=True)
    results_by_conn: dict[int, list[dict[str, Any]]] = {c: [] for c in args.connections}

    try:
        for r in range(1, args.rounds + 1):
            for conn in args.connections:
                print(f"[RUN] round={r}/{args.rounds} connections={conn} ...", flush=True)
                res = run_single(
                    exe=exe,
                    url=args.url,
                    connections=conn,
                    expected_size=probe.get("content_length"),
                    work_dir=temp_root,
                    timeout_s=args.timeout,
                    sample_interval=args.sample_interval,
                    keep_files=args.keep_files,
                )
                results_by_conn[conn].append(res)
                print(
                    f"  -> success={res['success']} speed={res['speed_mbs']:.2f} MB/s "
                    f"time={res['time_s']:.2f}s ram={res['peak_ram_mb']:.2f} MB "
                    f"cpu={res['avg_cpu_pct']:.1f}% cpu_s={res['cpu_seconds']:.2f}",
                    flush=True,
                )
    finally:
        if not args.out_dir and not args.keep_files:
            shutil.rmtree(temp_root, ignore_errors=True)

    md = render_markdown(args.url, probe, results_by_conn)
    print("\n" + md)

    if args.md_out:
        Path(args.md_out).write_text(md, encoding="utf-8")
        print(f"[WRITE] Markdown report saved to {args.md_out}")
    if args.json_out:
        payload = {
            "url": args.url,
            "probe": probe,
            "connections": args.connections,
            "rounds": args.rounds,
            "results": results_by_conn,
        }
        Path(args.json_out).write_text(json.dumps(payload, indent=2), encoding="utf-8")
        print(f"[WRITE] JSON report saved to {args.json_out}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
