# Performance Benchmarks — Radium vs IDM

Controlled local loopback HTTP 206 benchmark (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes** file served from a reusable 1 MiB in-memory buffer via `aiohttp`, zero ISP bottleneck).

- **Connections:** 8 concurrent HTTP Range connections (identical cap for both apps)
- **Rounds:** 10 alternating paired rounds (Experiment D candidate vs IDM; balanced order: `Radium → IDM` on odd rounds, `IDM → Radium` on even rounds), run in batches of ≤3 rounds with storage/Defender cooldown (`disk write < 5 MB/s` and `MsMpEng.exe < 15%` before each round). Output files were deleted before every run.
- **Metrics:** Sampled every 250 ms via `psutil` (exact `cpu_times()` CPU-seconds, RSS MB) + server-side byte/connection timestamps + byte-pattern verification across start, middle, and end 1 MiB slices.
- **Total CPU-Seconds:** Measured directly from process `user + system` CPU time (`psutil.Process.cpu_times()`). Comparing raw average CPU % across runs with different transfer durations is misleading; CPU-seconds measures actual CPU work performed to deliver and finalize the 2 GiB file.

> **Benchmark Scope Note:** Results below reflect the **Experiment D** candidate (`build/Release/radium.exe`, SHA256 `B1EBAB2249D3B9D5BA38308C252C795AF908C715DD274926A3CC2E505AB83BA7`) against IDM on a single local loopback NTFS volume. They do **not** establish universal superiority over IDM across all real-world networks, servers, or storage devices. Separate historical Isolated Engine Bench numbers (`57.21 MB` avg peak RAM / `387.59 MB/s`, 128-conn, no disk flush) are **not** directly comparable to the full 8-connection NTFS-flushed comparison below.

## 10-Round Alternating Comparison (Experiment D vs IDM, 8 Connections, 2 GiB Virtual File, `raw` Mode)

| Round | Radium MB/s | IDM MB/s | Radium Transfer (s) | IDM Transfer (s) | Radium Merge (s) | IDM Merge (s) | Radium Wall (s) | IDM Wall (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium CPU-s | IDM CPU-s | Radium Conns | IDM Conns | Radium Stalls (<50 MB/s) |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 666.25 | 237.25 | 3.08 | 8.67 | 0.19 | 2.49 | 3.27 | 11.17 | 40.79 | 45.01 | 6.56 | 12.64 | 13 | 13 | 0 |
| 2 | 266.79 | 256.01 | 7.69 | 8.05 | 0.09 | 2.54 | 7.78 | 10.59 | 42.21 | 45.40 | 7.22 | 11.00 | 12 | 15 | 13 |
| 3 | 390.85 | 253.28 | 5.25 | 8.12 | 0.21 | 2.36 | 5.46 | 10.48 | 41.65 | 46.00 | 6.05 | 11.17 | 18 | 13 | 8 |
| 4 | 329.16 | 250.32 | 6.23 | 8.22 | 0.21 | 2.34 | 6.45 | 10.55 | 42.12 | 45.45 | 5.73 | 11.92 | 11 | 15 | 10 |
| 5 | 642.80 | 249.45 | 3.19 | 8.25 | 0.06 | 4.10 | 3.24 | 12.34 | 41.08 | 45.35 | 6.22 | 10.91 | 9 | 14 | 0 |
| 6 | 593.54 | 256.85 | 3.45 | 8.02 | 0.10 | 4.84 | 3.56 | 12.86 | 41.76 | 46.09 | 7.00 | 11.09 | 10 | 16 | 0 |
| 7 | 687.34 | 250.44 | 2.98 | 8.22 | 0.26 | 2.39 | 3.24 | 10.60 | 41.42 | 44.92 | 5.72 | 12.17 | 15 | 13 | 0 |
| 8 | 596.57 | 253.81 | 3.44 | 8.11 | 0.29 | 6.08 | 3.73 | 14.17 | 41.84 | 45.12 | 6.12 | 11.02 | 8 | 11 | 0 |
| 9 | 625.41 | 252.23 | 3.28 | 8.17 | 0.25 | 2.37 | 3.53 | 10.55 | 41.11 | 46.12 | 6.27 | 10.78 | 13 | 17 | 0 |
| 10 | 324.25 | 249.84 | 6.33 | 8.23 | 0.23 | 2.48 | 6.56 | 10.72 | 41.95 | 45.39 | 5.59 | 12.31 | 15 | 12 | 11 |
| **Mean** | **512.30** | **250.95** | **4.49** | **8.21** | **0.19** | **3.20** | **4.68** | **11.40** | **41.59** | **45.48** | **6.25** | **11.50** | **12.40** | **13.90** | **4.20** |
| **Median** | **595.06** | **251.33** | **3.45** | **8.20** | **0.21** | **2.48** | **3.64** | **10.66** | **41.70** | **45.39** | **6.17** | **11.13** | **12.50** | **13.50** | **0.00** |
| **Std Dev (s)** | **163.91** | **5.45** | **1.73** | **0.18** | **0.08** | **1.33** | **1.72** | **1.28** | **0.48** | **0.44** | **0.54** | **0.68** | **3.06** | **1.85** | **5.55** |
| **IQR (Q3−Q1)** | **293.87** | **3.72** | **2.78** | **0.12** | **0.13** | **1.33** | **2.87** | **1.48** | **0.73** | **0.69** | **0.68** | **1.11** | **4.25** | **2.00** | **9.50** |

*Sample standard deviation (`n−1`) and linear-interpolated quartiles (Q1/Q3) matching `numpy`/`pandas` defaults. Byte verification: **10/10** passed for Radium and **10/10** passed for IDM. Note that `Radium Conns` / `IDM Conns` report total HTTP connections opened during the transfer (max concurrent capped at 8).*

## Key Findings (Experiment D vs IDM)

- **10/10 Round Wins (this loopback benchmark):** Radium outperformed IDM in all **10/10** paired rounds on throughput, transfer time, merge time, total wall-clock completion time, Peak RAM, and exact CPU-seconds, with **10/10 byte verification** for both applications.
- **Throughput:** Radium **595.06 MB/s** median (**512.30 MB/s** mean, min `266.79`, max `687.34`) vs IDM **251.33 MB/s** median (**250.95 MB/s** mean, min `237.25`, max `256.85`).
- **Total Completion Time (transfer + merge):** Radium **3.64 s** median (**4.68 s** mean) vs IDM **10.66 s** median (**11.40 s** mean).
- **Merge Time:** Radium **0.21 s** median (**0.19 s** mean, SD `0.08 s`) vs IDM **2.48 s** median (**3.20 s** mean, SD `1.33 s`).
- **Peak RAM:** Radium **41.70 MB** median (**41.59 MB** mean, SD `0.48 MB`) vs IDM **45.39 MB** median (**45.48 MB** mean, SD `0.44 MB`). Avg RAM: **37.36 MB** (Radium) vs **40.81 MB** (IDM).
- **Exact CPU Time (`user + system`):** Radium **6.17 CPU·s** median (**6.25 CPU·s** mean) vs IDM **11.13 CPU·s** median (**11.50 CPU·s** mean).
- **Connections Opened:** Radium **12.50** median (**12.40** mean, range `8–18`) vs IDM **13.50** median (**13.90** mean, range `11–17`).

## Remaining Throughput Instability (4/10 Rounds Stalled)

While Radium won all 10 rounds, **throughput stability remains substantially worse than IDM's** (**SD 163.91 MB/s, IQR 293.87 MB/s** vs IDM's **SD 5.45 MB/s, IQR 3.72 MB/s**):

| Subset | n | Speed Mean / Median (MB/s) | Speed SD / IQR | Transfer Mean (s) | Wall Mean (s) | Peak RAM Mean (MB) | CPU-s Mean |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **Stall-free** (`0` ticks `<50 MB/s`) | 6 | 635.32 / 634.11 | 37.59 / 56.61 | 3.24 | 3.43 | 41.33 | 6.32 |
| **With stalls** (`8–13` ticks `<50 MB/s`) | 4 | 327.76 / 326.71 | 50.70 / 34.70 | 6.37 | 6.56 | 41.98 | 6.15 |
| **Clean / post-Radium** (`prev != idm`) | 4 | 581.33 / 634.11 | 128.08 / 81.89 | 3.70 | 3.88 | 41.16 | 6.27 |
| **Post-IDM** (`prev == idm`) | 6 | 466.28 / 461.35 | 179.34 / 270.33 | 5.02 | 5.22 | 41.88 | 6.23 |

- **4/10 Radium rounds** (Rounds 2, 3, 4, and 10) experienced `8–13` transient 250 ms ticks below `50 MB/s` before recovering to full speed.
- Correlated OS/disk tracing and a bare Win32 `WriteFile` control test showed the same ~5 s post-IDM slowdown occurs outside Radium after IDM writes and merges a 2 GiB cached file; `sparse + FILE_FLAG_NO_BUFFERING` (`9.19 s`, `flush=0.00 s`) still outperformed `sparse + cached` (`11.62 s`, `flush=1.16 s`) under the same post-IDM condition.
- Even on Radium's slowest stalled round (Round 2: `266.79 MB/s`, `7.78 s` wall, `42.21 MB` Peak RAM, `7.22 CPU·s`), it remained ahead of every IDM round on speed, total wall time, Peak RAM, and CPU-seconds.

## Real-World HTTPS & Simulated WAN Validation

- **Simulated WAN (`bench_server.py --mode simulated --latency-ms 40`):**
  - **Unit correction:** `--rate-limit-mbps` in `bench_server.py` is applied **per connection** (`(rate_limit_mbps * 1_000_000) / 8` bytes/s per connection).
  - **200 Mbps aggregate test** (`--rate-limit-mbps 25` × 8 connections = `25,000,000 B/s` = **`23.84 MiB/s`** aggregate limit, 40 ms latency): measured **`23.95 MiB/s`** (**100.5%** of limit, `196,608,000` bytes, `conns=8/8`).
  - **1,600 Mbps aggregate test** (`--rate-limit-mbps 200` × 8 connections = `200,000,000 B/s` = **`190.73 MiB/s`** aggregate limit, 40 ms latency): 10 s snapshot measured **`190.53 MiB/s`** (**99.9%** of limit, `1,972,895,744` bytes, `conns=8/8`).
- **Public HTTPS (HTTP 206 Range):**
  - **GitHub Releases (`PortableGit-2.47.1-64-bit.7z.exe`, 62,954,096 bytes, 8 conns, CDN redirect):** **PASS** — `rc=0`, `62,954,096` bytes in `18.12 s` (`3.31 MB/s`).
  - **Unverified / blocked by host or network failures:** Hetzner (`fsn1-speed.hetzner.com/100MB.bin`, `nbg1`/`ash` probes) failed with `rc=2` / closed connections; OVH (`proof.ovh.net/files/100Mb.dat`) timed out (>120 s). Because those two hosts failed in this environment, **simultaneous public HTTPS downloads** and **public HTTPS pause/resume** remain unverified.

## What Changed in Experiment D (Reference)

- **Clean-continuation overlap verification** ([src/brisk_engine/http_download_engine.cpp](file:///c:/Users/sayed/Downloads/Radium/src/brisk_engine/http_download_engine.cpp)): skipped redundant 512-byte disk flush + readback on unbroken `res.ok()` window continuations while keeping full overlap verification on resumes, splits, steals, and errors.
- **256 MiB adaptive window ceiling** ([src/brisk_engine/http_download_engine.cpp](file:///c:/Users/sayed/Downloads/Radium/src/brisk_engine/http_download_engine.cpp)): raised `kMaxWindowBytes` from `64 MiB` to `256 MiB` to reduce unnecessary reconnects on fast links.
- **Bounded write budget & pool** ([src/brisk_engine/async_part_writer.hpp](file:///c:/Users/sayed/Downloads/Radium/src/brisk_engine/async_part_writer.hpp), [src/brisk_engine/async_part_writer.cpp](file:///c:/Users/sayed/Downloads/Radium/src/brisk_engine/async_part_writer.cpp)): `GlobalWriteBudget` / `m_task_budget` bounded at `8 MiB` (`kHoldMaxBytes = 10 MiB`), `kMaxInFlight = 6`, `RecyclePoolBuffer` capped at `512 KiB` (`kMaxSpareBlocks = 4`), preserving `1 MiB` coalescing and `512 KiB` socket buffers.

## Reproducing

### Local Loopback Comparison (Radium vs IDM, 8 Connections)

```bash
python benchmarks/bench_server.py --mode raw
python benchmarks/bench_runner.py --app radium --label run_1 --trigger --clean-before
python benchmarks/bench_runner.py --app idm --label run_1 --trigger --clean-before
```

### Real-World HTTPS Benchmark (TLS 1.3, 8 vs 128 Connections)

```bash
python benchmarks/bench_realworld.py --rounds 3 --connections 8 128
```

Pass `--url <https-url>` to benchmark any reachable public Range-capable CDN mirror or GitHub Release asset.
