#!/usr/bin/env python3
"""High-speed local HTTP 206 benchmark server using aiohttp.

Serves a virtual 2 GB file at /test_2gb.bin from a pre-allocated reusable
1 MB in-memory buffer with zero disk reads and minimal RAM usage.
"""

import argparse
import asyncio
import json
import os
import random
import re
import time
from datetime import datetime, timezone
from pathlib import Path

from aiohttp import web

VIRTUAL_FILE_SIZE = 2 * 1024 * 1024 * 1024  # 2,147,483,648 bytes (2 GiB)
CHUNK_SIZE = 1024 * 1024  # 1 MiB reusable buffer
BUFFER = bytes(bytearray((i * 131 + 17) & 0xFF for i in range(CHUNK_SIZE)))
BUFFER_MV = memoryview(BUFFER)

RANGE_RE = re.compile(r"bytes=(\d*)-(\d*)")
LOG_DIR = Path(__file__).resolve().parent
STATS_FILE = LOG_DIR / "last_server_run.json"
HISTORY_FILE = LOG_DIR / "server_runs.jsonl"


def now_iso() -> str:
    return datetime.now(timezone.utc).astimezone().strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]


class BenchState:
    def __init__(self, mode: str, rate_limit_mbps: float, latency_ms: float):
        self.mode = mode
        self.rate_limit_mbps = rate_limit_mbps
        self.latency_ms = latency_ms
        self.reset()
        self.idle_task: asyncio.Task | None = None

    def reset(self):
        self.run_id = int(time.time() * 1000)
        self.active_conns = 0
        self.max_conns = 0
        self.total_conns = 0
        self.total_bytes = 0
        self.first_byte_wall: float | None = None
        self.first_byte_mono: float | None = None
        self.last_byte_wall: float | None = None
        self.last_byte_mono: float | None = None
        self.summary_printed = False
        self.requests: list[dict] = []

    def to_summary(self) -> dict:
        duration = 0.0
        if self.first_byte_mono is not None and self.last_byte_mono is not None:
            duration = max(0.0001, self.last_byte_mono - self.first_byte_mono)
        avg_mb_s = (self.total_bytes / (1024 * 1024)) / duration if duration > 0 else 0.0
        return {
            "run_id": self.run_id,
            "mode": self.mode,
            "rate_limit_mbps": self.rate_limit_mbps,
            "latency_ms": self.latency_ms,
            "total_bytes": self.total_bytes,
            "total_mib": round(self.total_bytes / (1024 * 1024), 2),
            "total_connections": self.total_conns,
            "max_concurrent_connections": self.max_conns,
            "active_connections": self.active_conns,
            "first_byte_ts": self.first_byte_wall,
            "last_byte_ts": self.last_byte_wall,
            "duration_sec": round(duration, 4),
            "avg_speed_mbs": round(avg_mb_s, 2),
            "summary_printed": self.summary_printed,
        }

    def emit_summary(self):
        if self.total_bytes == 0 or self.summary_printed:
            return
        self.summary_printed = True
        summary = self.to_summary()
        print("\n" + "=" * 68, flush=True)
        print(f"[SUMMARY] mode={summary['mode']} | bytes={summary['total_bytes']:,} ({summary['total_mib']} MiB)", flush=True)
        print(
            f"  conns_total={summary['total_connections']} | max_concurrent={summary['max_concurrent_connections']} | "
            f"duration={summary['duration_sec']:.3f}s | avg_speed={summary['avg_speed_mbs']:.2f} MB/s",
            flush=True,
        )
        print("=" * 68 + "\n", flush=True)
        try:
            STATS_FILE.write_text(json.dumps(summary, indent=2), encoding="utf-8")
            with HISTORY_FILE.open("a", encoding="utf-8") as f:
                f.write(json.dumps(summary) + "\n")
        except OSError as exc:
            print(f"[WARN] Could not write summary file: {exc}", flush=True)


def parse_range(range_header: str | None, total_size: int) -> tuple[int, int, bool]:
    """Return (start, end, is_partial)."""
    if not range_header:
        return 0, total_size - 1, False
    m = RANGE_RE.search(range_header)
    if not m:
        return 0, total_size - 1, False
    start_s, end_s = m.group(1), m.group(2)
    if start_s == "" and end_s == "":
        return 0, total_size - 1, False
    if start_s == "":
        suffix = int(end_s)
        start = max(0, total_size - suffix)
        end = total_size - 1
    else:
        start = int(start_s)
        end = int(end_s) if end_s != "" else total_size - 1
    end = min(end, total_size - 1)
    if start > end or start >= total_size:
        raise web.HTTPRequestRangeNotSatisfiable(
            headers={"Content-Range": f"bytes */{total_size}"}
        )
    return start, end, True


def create_app(state: BenchState) -> web.Application:
    app = web.Application()

    async def schedule_idle_summary():
        await asyncio.sleep(1.5)
        if state.active_conns == 0 and state.total_bytes >= 1024 * 1024:
            state.emit_summary()

    async def handle_stats(request: web.Request) -> web.Response:
        return web.json_response(state.to_summary())

    async def handle_reset(request: web.Request) -> web.Response:
        if state.idle_task and not state.idle_task.done():
            state.idle_task.cancel()
        state.reset()
        print(f"[{now_iso()}] [RESET] stats cleared (mode={state.mode})", flush=True)
        return web.json_response({"ok": True, "mode": state.mode})

    async def handle_file(request: web.Request) -> web.StreamResponse:
        range_hdr = request.headers.get("Range")
        if request.method == "HEAD":
            print(f"[{now_iso()}] HEAD /test_2gb.bin Range={range_hdr or '-'}", flush=True)
            return web.Response(
                status=200,
                headers={
                    "Accept-Ranges": "bytes",
                    "Content-Length": str(VIRTUAL_FILE_SIZE),
                    "Content-Type": "application/octet-stream",
                    "Cache-Control": "no-store",
                },
            )

        start, end, is_partial = parse_range(range_hdr, VIRTUAL_FILE_SIZE)
        content_len = end - start + 1
        status = 206 if is_partial else 200
        headers = {
            "Accept-Ranges": "bytes",
            "Content-Length": str(content_len),
            "Content-Type": "application/octet-stream",
            "Cache-Control": "no-store",
        }
        if is_partial:
            headers["Content-Range"] = f"bytes {start}-{end}/{VIRTUAL_FILE_SIZE}"

        if state.idle_task and not state.idle_task.done():
            state.idle_task.cancel()

        resp = web.StreamResponse(status=status, headers=headers)
        await resp.prepare(request)

        # Simulated per-connection initial latency + jitter
        if state.mode == "simulated" and state.latency_ms > 0:
            jitter = random.uniform(-0.25, 0.25) * state.latency_ms
            await asyncio.sleep(max(0.0, (state.latency_ms + jitter) / 1000.0))

        state.total_conns += 1
        state.active_conns += 1
        if state.active_conns > state.max_conns:
            state.max_conns = state.active_conns
        conn_id = state.total_conns

        t_start_iso = now_iso()
        if state.first_byte_mono is None:
            state.first_byte_mono = time.monotonic()
            state.first_byte_wall = time.time()

        print(
            f"[{t_start_iso}] #{conn_id} OPEN {status} Range={range_hdr or 'full'} "
            f"({start}-{end}, len={content_len:,}) active={state.active_conns}",
            flush=True,
        )

        # Per-connection byte rate limit (in bytes/sec)
        bytes_per_sec = 0.0
        if state.mode == "simulated" and state.rate_limit_mbps > 0:
            bytes_per_sec = (state.rate_limit_mbps * 1_000_000.0) / 8.0

        sent = 0
        offset = start
        remaining = content_len
        conn_t0 = time.monotonic()
        disconnected = False

        try:
            while remaining > 0:
                if state.mode == "simulated" and bytes_per_sec > 0:
                    to_send = min(65536, remaining)
                else:
                    to_send = min(CHUNK_SIZE, remaining)

                buf_pos = offset % CHUNK_SIZE
                if buf_pos + to_send <= CHUNK_SIZE:
                    chunk = BUFFER_MV[buf_pos : buf_pos + to_send]
                else:
                    first_part = CHUNK_SIZE - buf_pos
                    chunk = BUFFER[buf_pos:] + BUFFER[: to_send - first_part]

                await resp.write(chunk)
                sent += to_send
                offset += to_send
                remaining -= to_send
                state.total_bytes += to_send
                state.last_byte_mono = time.monotonic()
                state.last_byte_wall = time.time()

                if state.mode == "simulated" and bytes_per_sec > 0:
                    expected_elapsed = sent / bytes_per_sec
                    actual_elapsed = time.monotonic() - conn_t0
                    sleep_s = expected_elapsed - actual_elapsed
                    if sleep_s > 0.001:
                        await asyncio.sleep(sleep_s)
        except (ConnectionResetError, BrokenPipeError, asyncio.CancelledError, OSError):
            disconnected = True
        finally:
            state.active_conns = max(0, state.active_conns - 1)
            t_end_iso = now_iso()
            state.last_byte_mono = time.monotonic()
            state.last_byte_wall = time.time()
            print(
                f"[{t_end_iso}] #{conn_id} CLOSE sent={sent:,} "
                f"range={start}-{end} disconnected={disconnected} active={state.active_conns}",
                flush=True,
            )
            if state.active_conns == 0 and state.total_bytes > 0:
                state.idle_task = asyncio.create_task(schedule_idle_summary())

        try:
            if not disconnected:
                await resp.write_eof()
        except (ConnectionResetError, BrokenPipeError, OSError):
            pass
        return resp

    app.router.add_route("HEAD", "/test_2gb.bin", handle_file)
    app.router.add_route("GET", "/test_2gb.bin", handle_file)
    app.router.add_get("/_stats", handle_stats)
    app.router.add_post("/_reset", handle_reset)
    return app


def main():
    parser = argparse.ArgumentParser(description="HTTP 206 Benchmark Server")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--mode", choices=["raw", "simulated"], default="raw")
    parser.add_argument("--rate-limit-mbps", type=float, default=10.0)
    parser.add_argument("--latency-ms", type=float, default=40.0)
    args = parser.parse_args()

    state = BenchState(args.mode, args.rate_limit_mbps, args.latency_ms)
    print(
        f"[{now_iso()}] Starting bench_server on http://{args.host}:{args.port}/test_2gb.bin "
        f"(size={VIRTUAL_FILE_SIZE:,} bytes, mode={args.mode}, "
        f"rate={args.rate_limit_mbps} Mbps, latency={args.latency_ms} ms)",
        flush=True,
    )
    web.run_app(create_app(state), host=args.host, port=args.port, print=None, access_log=None)


if __name__ == "__main__":
    main()
