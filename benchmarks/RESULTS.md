# Performance Benchmarks — Radium vs IDM

Controlled local loopback HTTP 206 benchmark (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes** file served from a reusable 1 MiB in-memory buffer via `aiohttp`, zero ISP bottleneck).

- **Connections:** 8 concurrent HTTP Range connections (identical cap for both apps)
- **Rounds:** 10 alternating paired rounds (**Candidate 1** vs IDM; balanced order: `Radium → IDM` on odd rounds, `IDM → Radium` on even rounds), run in batches of ≤3 rounds with storage/Defender cooldown (`disk write < 5 MB/s` and `MsMpEng.exe < 15%` before each round). Output files were deleted before every run.
- **Metrics:** Sampled every 250 ms via `psutil` (exact `cpu_times()` CPU-seconds, RSS MB) + server-side byte/connection timestamps + byte-pattern verification across start, middle, and end 1 MiB slices.
- **Total CPU-Seconds:** Measured directly from process `user + system` CPU time (`psutil.Process.cpu_times()`). Comparing raw average CPU % across runs with different transfer durations is misleading; CPU-seconds measures actual CPU work performed to deliver and finalize the 2 GiB file.

> **Benchmark Scope Note:** Results below reflect **Candidate 1** (`build/Release/radium.exe`, SHA256 `6A46CB6E2D94F7EF32AFBE855C4AC511EC804B91EB8E7AF92EF8443D03EFC3E7`, adding out-of-order `WaitForMultipleObjects` completion reaping on top of Experiment D) against IDM on a single local loopback NTFS volume. They do **not** establish universal superiority over IDM across all real-world networks, servers, or storage devices. Separate historical Isolated Engine Bench numbers (`57.21 MB` avg peak RAM / `387.59 MB/s`, 128-conn, no disk flush) are **not** directly comparable to the full 8-connection NTFS-flushed comparison below.

## 10-Round Alternating Comparison (Candidate 1 vs IDM, 8 Connections, 2 GiB Virtual File, `raw` Mode)

| Round | Radium MiB/s | IDM MiB/s | Radium Transfer (s) | IDM Transfer (s) | Radium Merge (s) | IDM Merge (s) | Radium Wall (s) | IDM Wall (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium CPU-s | IDM CPU-s | Radium Conns | IDM Conns | Radium Stalls (<50 MiB/s) |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 694.23 | 224.34 | 2.95 | 9.17 | 0.05 | 5.59 | 3.01 | 14.76 | 41.86 | 43.20 | 5.81 | 13.66 | 11 | 13 | 0 |
| 2 | 484.38 | 206.86 | 4.24 | 9.95 | 0.17 | 2.97 | 4.40 | 12.93 | 41.61 | 43.11 | 7.42 | 13.45 | 12 | 17 | 2 |
| 3 | 630.69 | 182.61 | 3.25 | 11.27 | 0.10 | 3.93 | 3.35 | 15.20 | 40.30 | 44.04 | 5.89 | 15.00 | 10 | 13 | 0 |
| 4 | 494.00 | 172.92 | 4.16 | 11.89 | 0.26 | 8.85 | 4.40 | 20.73 | 41.93 | 45.18 | 6.95 | 17.03 | 17 | 12 | 3 |
| 5 | 349.34 | 176.10 | 5.88 | 11.69 | 0.21 | 9.85 | 6.09 | 21.55 | 42.01 | 44.85 | 6.97 | 15.06 | 10 | 11 | 9 |
| 6 | 588.40 | 189.89 | 3.48 | 10.83 | 0.19 | 10.41 | 3.67 | 21.24 | 42.16 | 45.73 | 6.94 | 14.38 | 9 | 11 | 0 |
| 7 | 581.15 | 199.57 | 3.53 | 10.31 | 0.11 | 3.84 | 3.64 | 14.15 | 41.47 | 44.96 | 6.38 | 14.89 | 14 | 14 | 0 |
| 8 | 506.79 | 205.97 | 4.05 | 10.00 | 0.34 | 5.87 | 4.39 | 15.88 | 42.19 | 45.20 | 7.02 | 13.19 | 9 | 15 | 1 |
| 9 | 568.10 | 226.17 | 3.61 | 9.09 | 0.19 | 9.81 | 3.81 | 18.89 | 42.10 | 45.79 | 6.12 | 12.91 | 11 | 10 | 0 |
| 10 | 604.77 | 219.45 | 3.39 | 9.38 | 0.19 | 2.86 | 3.58 | 12.23 | 42.15 | 44.97 | 6.97 | 13.75 | 14 | 14 | 0 |
| **Mean** | **550.18** | **200.39** | **3.85** | **10.36** | **0.18** | **6.40** | **4.03** | **16.76** | **41.78** | **44.70** | **6.65** | **14.33** | **11.70** | **13.00** | **1.50** |
| **Median** | **574.62** | **202.77** | **3.57** | **10.16** | **0.19** | **5.73** | **3.74** | **15.54** | **41.97** | **44.97** | **6.95** | **14.06** | **11.00** | **13.00** | **0.00** |
| **Std Dev (s)** | **95.83** | **19.57** | **0.82** | **1.02** | **0.08** | **3.05** | **0.86** | **3.54** | **0.57** | **0.95** | **0.55** | **1.22** | **2.58** | **2.11** | **2.84** |
| **IQR (Q3−Q1)** | **103.48** | **31.87** | **0.71** | **1.64** | **0.08** | **5.71** | **0.81** | **5.97** | **0.47** | **0.95** | **0.78** | **1.47** | **3.50** | **2.75** | **1.75** |

*Sample standard deviation (`n−1`) and linear-interpolated quartiles (Q1/Q3) matching `numpy`/`pandas` defaults. Byte verification: **10/10** passed for Radium and **10/10** passed for IDM. Note that `Radium Conns` / `IDM Conns` report total HTTP connections opened during the transfer (max concurrent capped at 8).*

## Key Findings (Candidate 1 vs Experiment D vs IDM)

- **10/10 Round Wins (this loopback benchmark):** Candidate 1 outperformed IDM in all **10/10** paired rounds on throughput, transfer time, merge time, total wall-clock completion time, Peak RAM, and exact CPU-seconds, with **10/10 byte verification** for both applications.
- **Throughput:** Radium **574.62 MiB/s** median (**550.18 MiB/s** mean, min `349.34`, max `694.23`) vs IDM **202.77 MiB/s** median (**200.39 MiB/s** mean, min `172.92`, max `226.17`).
- **Total Completion Time (transfer + merge):** Radium **3.74 s** median (**4.03 s** mean, worst `6.09 s`) vs IDM **15.54 s** median (**16.76 s** mean, best `12.23 s`).
- **Merge Time:** Radium **0.19 s** median (**0.18 s** mean, SD `0.08 s`) vs IDM **5.73 s** median (**6.40 s** mean, SD `3.05 s`).
- **Peak RAM:** Radium **41.97 MB** median (**41.78 MB** mean, SD `0.57 MB`) vs IDM **44.97 MB** median (**44.70 MB** mean, SD `0.95 MB`). Avg RAM: **38.03 MB** (Radium) vs **40.42 MB** (IDM).
- **Exact CPU Time (`user + system`):** Radium **6.95 CPU·s** median (**6.65 CPU·s** mean) vs IDM **14.06 CPU·s** median (**14.33 CPU·s** mean).
- **Connections Opened:** Radium **11.00** median (**11.70** mean, range `9–17`) vs IDM **13.00** median (**13.00** mean, range `10–17`).
- **Gain vs Experiment D (prior FIFO baseline, `512.30 MiB/s` mean, `163.91 MiB/s` SD, `42` stall ticks):** Mean speed **+7.4%**, worst round **+30.9%** (`266.79 → 349.34 MiB/s`), SD **−41.5%** (`163.91 → 95.83 MiB/s`), IQR **−64.8%** (`293.87 → 103.48 MiB/s`), stall ticks **−64.3%** (`42 → 15`).

## Remaining Throughput Instability (SD Target `< 50 MiB/s` Remains Unmet)

**Disclosure:** Candidate 1's overall throughput standard deviation is **`95.83 MiB/s`** (IQR `103.48 MiB/s`) vs IDM's `19.57 MiB/s` (IQR `31.87 MiB/s`). The strict **`< 50 MiB/s` SD target remains unmet** across all 10 rounds.

| Subset | n | Speed Mean / Median (MiB/s) | Speed SD / IQR | Transfer Mean (s) | Wall Mean (s) | Peak RAM Mean (MB) | CPU-s Mean |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **Stall-free** (`0` ticks `<50 MiB/s`) | 6 | 611.22 / 596.59 | 46.03 / 41.25 | 3.37 | 3.51 | 41.67 | 6.35 |
| **With stalls** (`1–9` ticks `<50 MiB/s`) | 4 | 458.63 / 489.19 | 73.43 / 46.58 | 4.58 | 4.82 | 41.94 | 7.09 |
| **Clean / post-Radium** (`prev != idm`) | 4 | 560.59 / 599.39 | 149.95 / 133.16 | 3.92 | 4.06 | 41.57 | 6.20 |
| **Post-IDM** (`prev == idm`) | 6 | 543.25 / 543.97 | 53.81 / 89.39 | 3.81 | 4.01 | 41.92 | 6.95 |

- **4/10 rounds** (R02: 2 ticks, R04: 3 ticks, R05: 9 ticks, R08: 1 tick) experienced transient `<50 MiB/s` ticks before recovering to full speed.
- Correlated OS/disk tracing showed `srvMB/s == radWMB/s == dskWMB/s` and `radCPU = 0.0%` during stalls (threads blocked in kernel `WriteFile` wait), with Windows Defender (`MsMpEng.exe`) occasionally spiking to `163–305.5%` CPU on close/rename.
- Bare Win32 `sparse + FILE_FLAG_NO_BUFFERING` control writes (zero Radium code, zero HTTP) still swung from **`222.5 MiB/s` (25 stalls)** to **`378.8 MiB/s` (7 stalls)** (**SD = `110.5 MiB/s`**) on the same NVMe SSD (`SAMSUNG MZVLB512HAJQ-000H1`), confirming an external storage/OS latency floor.

## Test Rig

- **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
- **OS:** Microsoft Windows 11 Pro Build 26300

## Real-World HTTPS & Simulated WAN Validation

- **Simulated WAN (`bench_server.py --mode simulated --latency-ms 40`):**
  - **Unit correction:** `--rate-limit-mbps` in `bench_server.py` is **per connection** (`(rate_limit_mbps * 1_000_000) / 8` bytes/s per connection).
  - **200 Mbps aggregate test** (`--rate-limit-mbps 25` × 8 connections = `25,000,000 B/s` = **`23.84 MiB/s`** aggregate limit, 40 ms latency): Candidate 1 measured **`23.87 MiB/s`** (**100.1%** of limit, `196,739,072` bytes, `conns=8/8`).
- **Public HTTPS (HTTP 206 Range):**
  - **GitHub Releases (`PortableGit-2.47.1-64-bit.7z.exe`, 62,954,096 bytes, 8 conns, CDN redirect):** **PASS** — `rc=0`, `62,954,096` bytes (`34.80 s`, `1.73 MB/s`, variable external route; Experiment D earlier measured `18.12 s`, `3.31 MB/s`).
  - **Unverified / blocked by host or network failures:** Hetzner (`fsn1-speed.hetzner.com/100MB.bin`, `nbg1`/`ash` probes) failed with `rc=2` / closed connections; OVH (`proof.ovh.net/files/100Mb.dat`) timed out (>120 s). Because those two hosts failed in this environment, **simultaneous public HTTPS downloads** and **public HTTPS pause/resume** remain unverified.

## What Changed in Candidate 1

- **Out-of-order completion reaping** ([src/brisk_engine/async_part_writer.cpp](file:///c:/Users/sayed/Downloads/Radium/src/brisk_engine/async_part_writer.cpp#L622-L669)): replaced strict-FIFO `inflight.front()` blocking with `HasOverlappedIoCompleted()` scanning + `WaitForMultipleObjects(..., FALSE, INFINITE)` so a slow sparse NTFS extent allocation does not head-of-line block completed writes.
- **Preserved Experiment D settings:** clean-continuation overlap verification skip, `256 MiB` adaptive window ceiling, `8 MiB` write budget (`kHoldMaxBytes = 10 MiB`), `QD=6`, `1 MiB` coalescing, `512 KiB` socket buffers, `512 KiB` recycle pool (`kMaxSpareBlocks = 4`), and `sparse + FILE_FLAG_NO_BUFFERING`.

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
