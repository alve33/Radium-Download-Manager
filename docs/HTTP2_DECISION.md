# HTTP/2 Decision Record — Radium Download Manager

**Date:** 19 December 2026  
**Status:** Accepted  
**Applies to:** `src/brisk_engine/http_client.cpp`, `src/brisk_engine/http_download_engine.cpp`

## Decision

Radium uses **multi-connection HTTP/1.1 range requests** via WinHTTP for segmented file transfers by default, with WinHTTP's optional HTTP/2 negotiation allowed only where WinHTTP chooses it on single-stream requests (or bot-check fallback paths). Radium does **not** multiplex parallel segmented range workers over a single shared HTTP/2 connection, and does not ship an HTTP/3 (QUIC) path in this release.

## Rationale

1. **Per-connection fairness & head-of-line blocking:** Segmented downloading achieves speedups against per-TCP-connection server throttles and lossy links by opening *N* independent TCP sockets. Multiplexing all *N* byte-range streams over one HTTP/2 TCP connection collapses them into a single congestion window and single per-connection rate cap, defeating parallel range acceleration.
2. **Tail recovery & preemption:** Radium's `SegmentScheduler` relies on per-socket TTFB preemption, adaptive `STALL_GAPS` recycling, and zero-duplicate tail takeover (`tail_policy.hpp`). Isolating each worker on its own socket ensures canceling or preempting one stalled range never disrupts peer streams.
3. **Windows platform stability (HTTP/3):** WinHTTP's QUIC/HTTP/3 surface is not uniformly available or stable across supported Windows 10/11 builds. Revisit HTTP/3 when WinHTTP exposes a consistent, testable API across target OS versions.

## Future Work

- Persist per-host `h2_ok` capability flags in the existing `host_policy` SQLite v3 table (`h2_ok INTEGER DEFAULT -1`) when adding explicit per-host protocol fallback diagnostics.
- Add an opt-in `http2_mode` setting (`auto` / `off` / `force`) with a UI warning if `force` caps segmentation.
