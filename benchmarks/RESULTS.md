# Performance Benchmarks — Radium vs IDM

Controlled local loopback HTTP 206 benchmark (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes** file served from a reusable 1 MiB in-memory buffer via `aiohttp`, zero ISP bottleneck).

- **Connections:** 8 concurrent HTTP Range connections (identical for both apps)
- **Rounds:** 10 alternating paired rounds (`Radium` then `IDM`), output file deleted before every run
- **Metrics:** Sampled every 250 ms via `psutil` (CPU %, RSS MB, disk write rate) + server-side byte/connection timestamps
- **Total CPU-Seconds:** Computed as `(Avg CPU % / 100) × Transfer Time (s)`. Comparing raw average CPU % across runs with different transfer durations is misleading; CPU-seconds measures actual CPU work performed to deliver the 2 GiB file.

> **Benchmark Scope Note:** Separate isolated engine numbers cited in historical release notes (`57.21 MB` avg peak RAM / `387.59 MB/s` throughput) come from an **Isolated Engine Bench (128-conn, no disk flush)** and are **not** directly comparable to the full desktop 8-connection NTFS-flushed alternating comparison below.

## 10-Round Alternating Comparison (8 Connections, 2 GiB Virtual File, `raw` Mode)

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % | Radium CPU-s | IDM CPU-s |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 315.27 | 233.66 | 6.50 | 8.81 | 0.82 | 13.85 | 130.86 | 44.81 | 96.6 | 54.7 | 6.28 | 4.82 |
| 2 | 124.87 | 250.43 | 16.66 | 8.22 | 0.46 | 2.62 | 128.63 | 45.02 | 38.7 | 99.1 | 6.45 | 8.15 |
| 3 | 106.43 | 251.34 | 19.38 | 8.19 | 0.43 | 4.37 | 129.30 | 45.68 | 38.0 | 85.5 | 7.36 | 7.00 |
| 4 | 128.30 | 261.73 | 16.09 | 7.86 | 0.36 | 3.44 | 128.35 | 48.16 | 40.0 | 93.6 | 6.44 | 7.36 |
| 5 | 107.76 | 270.82 | 19.08 | 7.59 | 0.43 | 2.69 | 131.38 | 47.62 | 41.2 | 99.7 | 7.86 | 7.57 |
| 6 | 139.95 | 272.01 | 14.64 | 7.56 | 0.28 | 2.52 | 127.83 | 48.67 | 54.5 | 99.8 | 7.98 | 7.54 |
| 7 | 119.33 | 272.38 | 17.19 | 7.56 | 0.63 | 4.75 | 129.12 | 49.82 | 39.6 | 82.5 | 6.81 | 6.24 |
| 8 | 175.79 | 280.95 | 11.66 | 7.33 | 0.31 | 9.84 | 129.71 | 50.63 | 50.8 | 60.8 | 5.92 | 4.46 |
| 9 | 158.08 | 273.86 | 13.00 | 7.52 | 0.24 | 6.06 | 131.21 | 51.62 | 63.7 | 77.2 | 8.28 | 5.81 |
| 10 | 225.31 | 277.85 | 9.09 | 7.41 | 0.42 | 2.41 | 132.25 | 53.07 | 60.5 | 100.9 | 5.50 | 7.48 |
| **Mean** | **160.11** | **264.50** | **14.33** | **7.80** | **0.44** | **5.26** | **129.86** | **48.51** | **52.4** | **85.4** | **6.89** | **6.64** |
| **Median** | **134.12** | **271.41** | **15.37** | **7.57** | **0.42** | **3.91** | **129.50** | **48.41** | **46.0** | **89.6** | **6.63** | **7.18** |
| **Std Dev (s)** | **65.42** | **15.00** | **4.25** | **0.47** | **0.17** | **3.79** | **1.48** | **2.82** | **18.2** | **16.8** | **0.94** | **1.26** |
| **IQR (Q3−Q1)** | **50.65** | **19.55** | **5.06** | **0.58** | **0.13** | **3.09** | **2.37** | **4.26** | **19.3** | **21.0** | **1.42** | **1.61** |

*Sample standard deviation (`n−1`) and linear-interpolated quartiles (Q1/Q3) matching `numpy`/`pandas` defaults.*

## Key Findings

- **Merge Time (Radium wins 10/10):** **0.42 s** median (**0.44 s** mean, SD 0.17 s) vs IDM's **3.91 s** median (**5.26 s** mean, SD 3.79 s) — **9.3× faster median / 11.95× faster mean**.
- **Total CPU Work (CPU-Seconds, effectively tied):** Radium's mean is **6.89 CPU·s** (median **6.63 CPU·s**, SD 0.94) vs IDM's **6.64 CPU·s** (median **7.18 CPU·s**, SD 1.26). Radium's lower *average CPU %* (52.4% vs 85.4%) is largely a denominator effect of its longer transfer time (14.33 s vs 7.80 s) — **not** a 38.6% reduction in total CPU work.
- **Throughput (IDM faster on 8-conn loopback):** Radium median **134.12 MB/s** (mean **160.11 MB/s**, SD 65.42) vs IDM median **271.41 MB/s** (mean **264.50 MB/s**, SD 15.00).
- **Peak RAM:** Radium **129.50 MB** median (**129.86 MB** mean, SD 1.48 MB) vs IDM **48.41 MB** median (**48.51 MB** mean, SD 2.82 MB).

## Variance Analysis: Round 1 Outlier (`315.27 MB/s`) vs Rounds 2–10 (`106–225 MB/s`)

Radium hit **315.27 MB/s** in Round 1 (6.50 s, 96.6% avg CPU, 6.28 CPU·s) — faster than every IDM round — then dropped to a **128.30 MB/s median** (**142.87 MB/s mean**, SD **38.36 MB/s**) across Rounds 2–10 while maintaining nearly constant total CPU work (**5.50–8.28 CPU·s**). That flat CPU-second profile indicates I/O wait / write-back backpressure rather than CPU contention. Primary factors in back-to-back loopback runs:

1. **OS Page-Cache Warming & Dirty-Page Writeback:** In Round 1, the Windows standby/modified page lists start empty, allowing sparse NTFS writes to complete into RAM at >300 MB/s. In Rounds 2–10, repeated 2 GiB allocations and deletes immediately back-to-back saturate the OS dirty-page threshold, triggering synchronous memory-manager writeback stalls.
2. **NTFS Flush Budgeting (`GlobalWriteBudget`):** Radium enforces a two-tier write budget (`32 MiB` steady → `256 MiB` expanded during `FlushFileBuffers` stalls) and pauses segments via `PauseForDiskWait`. When disk writeback lags during back-to-back runs, the write budget intentionally throttles network reads to bound peak RAM (explaining Radium's ultra-tight RAM SD of **1.48 MB**).
3. **Real-Time Antivirus Scanning (Windows Defender):** Creating, truncating, and rewriting a fresh 2 GiB `.part` file on every round triggers NTFS minifilter inspection (`MsMpEng.exe`) on close/rename and write bursts, disproportionately stalling later rounds when queued scan work overlaps subsequent transfers.

> Because this test uses `127.0.0.1` loopback with an 8-connection cap, it primarily measures NTFS writeback and AV overhead rather than real-world internet latency or TLS 1.3 throughput. Use `benchmarks/bench_realworld.py` below to evaluate real CDN transfers across **8 vs 128 connections**.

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

Pass `--url <https-url>` to benchmark any public Range-capable CDN mirror or GitHub Release asset (defaults to a public Hetzner speed-test mirror).
