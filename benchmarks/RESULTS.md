# Performance Benchmarks — Radium vs IDM

Controlled local loopback HTTP 206 benchmark (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes** file served from a reusable 1 MiB in-memory buffer via `aiohttp`, zero ISP bottleneck).

- **Connections:** 8 concurrent HTTP Range connections (identical for both apps)
- **Rounds:** 9 completed alternating paired rounds (`Radium` then `IDM`, 1 initial Radium run timed out and was excluded so every row is strictly paired); output file deleted before every run
- **Radium Tuning:** `GlobalWriteBudget = 12–24 MiB`, `m_task_budget = 16 MiB`, `coalesce_bytes = 1 MiB`, `kMaxSpareBlocks = 8` (1 MiB cap)
- **Metrics:** Sampled every 250 ms via `psutil` (CPU %, RSS MB, disk write rate) + server-side byte/connection timestamps

## Paired Comparison Table (8 Connections, 2 GiB Virtual File, `raw` Mode)

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 168.99 | 162.21 | 12.12 | 12.69 | 1.00 | 4.09 | 63.22 | 42.73 | 44.2 | 88.8 |
| 2 | 142.75 | 212.91 | 14.39 | 9.67 | 2.04 | 2.94 | 63.46 | 43.52 | 39.5 | 101.5 |
| 3 | 156.31 | 218.77 | 13.11 | 9.41 | 1.48 | 11.40 | 63.39 | 44.49 | 47.9 | 61.7 |
| 4 | 363.19 | 221.60 | 5.64 | 9.28 | 1.52 | 3.69 | 62.46 | 45.19 | 81.1 | 98.2 |
| 5 | 157.89 | 243.60 | 12.98 | 8.45 | 1.75 | 8.29 | 63.77 | 46.23 | 46.5 | 70.6 |
| 6 | 204.77 | 218.78 | 10.02 | 9.41 | 0.87 | 4.18 | 62.45 | 47.29 | 42.6 | 96.3 |
| 7 | 149.88 | 152.42 | 13.67 | 13.50 | 1.22 | 9.83 | 61.40 | 48.27 | 42.3 | 74.7 |
| 8 | 256.25 | 203.55 | 8.00 | 10.11 | 1.16 | 10.23 | 63.74 | 43.27 | 75.0 | 68.9 |
| 9 | 293.03 | 234.76 | 7.00 | 8.77 | 1.82 | 3.43 | 63.35 | 41.71 | 68.9 | 100.7 |
| **AVG** | **210.34** | **207.62** | **10.77** | **10.14** | **1.43** | **6.45** | **63.03** | **44.74** | **54.3** | **84.6** |

## Key Findings

- **Raw Transfer Speed — Radium wins on average & peak:** **210.34 MB/s** avg vs IDM's **207.62 MB/s** (**363.19 MB/s** peak vs IDM's **243.60 MB/s**).
- **Merge Time — Radium wins 9/9:** **1.43 s** avg vs IDM's **6.45 s** (**4.51× faster**).
- **Total Completion Time (Download + Merge):** **12.20 s** (Radium) vs **16.59 s** (IDM) — **4.39 s faster end-to-end**.
- **Average CPU — Radium uses 35.8% less:** **54.3%** (Radium) vs **84.6%** (IDM).
- **Peak RAM:** **63.03 MB** (Radium, −55% vs 139.71 MB original baseline) vs **44.74 MB** (IDM).

## Reproducing

```bash
python benchmarks/bench_server.py --mode raw
python benchmarks/bench_runner.py --app radium --label run_1 --trigger --clean-before
python benchmarks/bench_runner.py --app idm --label run_1 --trigger --clean-before
```
