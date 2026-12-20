#!/usr/bin/env python3
"""Resource-monitoring benchmark runner for Radium Download Manager vs IDM.

Samples CPU (%), RAM (MB), and disk write rate (MB/s) every 250 ms using psutil
while the target app downloads http://127.0.0.1:8080/test_2gb.bin.
"""

import argparse
import json
import os
import subprocess
import time
import urllib.request
from pathlib import Path

import psutil

SERVER_URL = "http://127.0.0.1:8080"
TARGET_SIZE = 2 * 1024 * 1024 * 1024  # 2,147,483,648 bytes
ROOT_DIR = Path(__file__).resolve().parent
RESULTS_JSONL = ROOT_DIR / "runner_results.jsonl"

RADIUM_EXE = r"C:\Users\sayed\Downloads\Radium\dist\Radium.exe"
IDM_EXE = r"C:\Program Files (x86)\Internet Download Manager\IDMan.exe"


def http_get_json(path: str) -> dict:
    with urllib.request.urlopen(f"{SERVER_URL}{path}", timeout=5) as r:
        return json.loads(r.read().decode("utf-8"))


def http_reset():
    req = urllib.request.Request(f"{SERVER_URL}/_reset", method="POST")
    with urllib.request.urlopen(req, timeout=5) as r:
        return json.loads(r.read().decode("utf-8"))


def find_target_procs(app: str) -> list[psutil.Process]:
    name_sub = "radium" if app == "radium" else "idman"
    found = []
    for p in psutil.process_iter(["pid", "name"]):
        try:
            pname = (p.info["name"] or "").lower()
            if name_sub in pname and "nmh" not in pname and "test" not in pname:
                found.append(p)
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            pass
    return found


def is_file_complete_and_unlocked(output_dir: Path) -> Path | None:
    if not output_dir.exists():
        return None
    for f in output_dir.iterdir():
        if not f.is_file():
            continue
        if f.name.endswith((".part", ".tmp", ".crdownload", ".radium")):
            continue
        try:
            if f.stat().st_size == TARGET_SIZE:
                with f.open("rb"):
                    return f
        except OSError:
            continue
    return None


def main():
    parser = argparse.ArgumentParser(description="Benchmark runner for Radium vs IDM")
    parser.add_argument("--app", choices=["radium", "idm"], required=True)
    parser.add_argument("--label", required=True)
    parser.add_argument("--url", default=f"{SERVER_URL}/test_2gb.bin")
    parser.add_argument("--output-dir", default=None)
    parser.add_argument("--trigger", action="store_true", help="Attempt CLI trigger for IDM")
    parser.add_argument("--clean-before", action="store_true", help="Delete files in output dir before run")
    parser.add_argument("--wait-timeout", type=int, default=600, help="Seconds to wait for download start/finish")
    args = parser.parse_args()

    out_dir = Path(args.output_dir) if args.output_dir else (ROOT_DIR / "downloads" / args.app)
    out_dir.mkdir(parents=True, exist_ok=True)

    if args.clean_before:
        for f in out_dir.iterdir():
            if f.is_file():
                try:
                    f.unlink()
                    print(f"[CLEAN] Removed {f}", flush=True)
                except OSError as exc:
                    print(f"[WARN] Could not remove {f}: {exc}", flush=True)

    http_reset()
    print(f"\n[RUNNER] app={args.app} label={args.label}", flush=True)
    print(f"  URL:        {args.url}", flush=True)
    print(f"  Output Dir: {out_dir}", flush=True)

    if args.trigger and args.app == "idm" and os.path.exists(IDM_EXE):
        cmd = [IDM_EXE, "/d", args.url, "/p", str(out_dir), "/f", "test_2gb.bin", "/n"]
        print(f"  Triggering IDM CLI: {' '.join(cmd)}", flush=True)
        subprocess.Popen(cmd)
    elif args.trigger and args.app == "radium" and os.path.exists(RADIUM_EXE):
        db_path = ROOT_DIR / f"radium_{args.label}.db"
        if db_path.exists():
            try:
                db_path.unlink()
            except OSError:
                pass
        cmd = [
            RADIUM_EXE,
            "--download", args.url,
            "--db", str(db_path),
            "--out", str(out_dir),
            "--connections", "8",
            "--allow-loopback",
        ]
        print(f"  Triggering Radium CLI: {' '.join(cmd)}", flush=True)
        subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    else:
        print("  Waiting for download to start on the server...", flush=True)

    # Prime CPU counters
    for p in find_target_procs(args.app):
        try:
            p.cpu_percent(interval=None)
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            pass

    start_wait = time.monotonic()
    started = False
    cpu_samples: list[float] = []
    ram_samples: list[float] = []
    write_rates_mbs: list[float] = []
    prev_write_bytes: dict[int, int] = {}
    prev_t = time.monotonic()
    file_unlocked_ts: float | None = None
    last_stats: dict = {}

    while True:
        now = time.monotonic()
        if now - start_wait > args.wait_timeout:
            print("[ERROR] Timed out waiting for download.", flush=True)
            return

        try:
            stats = http_get_json("/_stats")
            last_stats = stats
        except Exception:
            stats = last_stats

        if not started and stats.get("total_bytes", 0) > 0:
            started = True
            print(f"[START] First byte detected on server! (mode={stats.get('mode')})", flush=True)

        if started:
            procs = find_target_procs(args.app)
            dt = max(0.05, now - prev_t)
            total_cpu = 0.0
            total_rss_mb = 0.0
            total_write_delta = 0

            for p in procs:
                try:
                    total_cpu += p.cpu_percent(interval=None)
                    total_rss_mb += p.memory_info().rss / (1024 * 1024)
                    io = p.io_counters()
                    prev = prev_write_bytes.get(p.pid)
                    if prev is not None and io.write_bytes >= prev:
                        total_write_delta += io.write_bytes - prev
                    prev_write_bytes[p.pid] = io.write_bytes
                except (psutil.NoSuchProcess, psutil.AccessDenied):
                    continue

            cpu_samples.append(total_cpu)
            ram_samples.append(total_rss_mb)
            write_rates_mbs.append((total_write_delta / (1024 * 1024)) / dt)
            prev_t = now

            if stats.get("active_connections", 0) == 0 and stats.get("total_bytes", 0) >= TARGET_SIZE:
                done_file = is_file_complete_and_unlocked(out_dir)
                if done_file is not None:
                    file_unlocked_ts = time.time()
                    print(f"[DONE] Complete unlocked file detected: {done_file}", flush=True)
                    break
                # Allow up to 30s for segment merging after last byte
                last_b = stats.get("last_byte_ts") or time.time()
                if time.time() - last_b > 30:
                    print("[WARN] Server finished but file not yet unlocked in output_dir after 30s.", flush=True)
                    break

        time.sleep(0.25)

    last_byte_ts = last_stats.get("last_byte_ts")
    merge_time_sec = None
    if file_unlocked_ts is not None and last_byte_ts is not None:
        merge_time_sec = round(max(0.0, file_unlocked_ts - last_byte_ts), 4)

    result = {
        "app": args.app,
        "label": args.label,
        "mode": last_stats.get("mode"),
        "rate_limit_mbps": last_stats.get("rate_limit_mbps"),
        "latency_ms": last_stats.get("latency_ms"),
        "total_bytes": last_stats.get("total_bytes", 0),
        "duration_sec": last_stats.get("duration_sec", 0.0),
        "avg_speed_mbs": last_stats.get("avg_speed_mbs", 0.0),
        "max_concurrent_connections": last_stats.get("max_concurrent_connections", 0),
        "merge_time_sec": merge_time_sec,
        "avg_cpu_pct": round(sum(cpu_samples) / len(cpu_samples), 2) if cpu_samples else 0.0,
        "peak_cpu_pct": round(max(cpu_samples), 2) if cpu_samples else 0.0,
        "peak_ram_mb": round(max(ram_samples), 2) if ram_samples else 0.0,
        "avg_disk_write_mbs": round(sum(write_rates_mbs) / len(write_rates_mbs), 2) if write_rates_mbs else 0.0,
        "peak_disk_write_mbs": round(max(write_rates_mbs), 2) if write_rates_mbs else 0.0,
        "samples": len(cpu_samples),
    }

    print("\n--- RUN RESULT ---")
    print(json.dumps(result, indent=2), flush=True)
    with RESULTS_JSONL.open("a", encoding="utf-8") as f:
        f.write(json.dumps(result) + "\n")


if __name__ == "__main__":
    main()
