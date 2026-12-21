# Performance Benchmarks — Radium vs IDM

Controlled local loopback HTTP 206 benchmark (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes** file served from a reusable 1 MiB in-memory buffer via `aiohttp`, zero ISP bottleneck).

- **Connections:** 8 concurrent HTTP Range connections (identical for both apps)
- **Rounds:** 10 alternating paired rounds (`Radium` then `IDM`), output file deleted before every run
- **Metrics:** Sampled every 250 ms via `psutil` (CPU %, RSS MB, disk write rate) + server-side byte/connection timestamps

## 10-Round Alternating Comparison (8 Connections, 2 GiB Virtual File, `raw` Mode)

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 315.27 | 233.66 | 6.50 | 8.81 | 0.82 | 13.85 | 130.86 | 44.81 | 96.6 | 54.7 |
| 2 | 124.87 | 250.43 | 16.66 | 8.22 | 0.46 | 2.62 | 128.63 | 45.02 | 38.7 | 99.1 |
| 3 | 106.43 | 251.34 | 19.38 | 8.19 | 0.43 | 4.37 | 129.30 | 45.68 | 38.0 | 85.5 |
| 4 | 128.30 | 261.73 | 16.09 | 7.86 | 0.36 | 3.44 | 128.35 | 48.16 | 40.0 | 93.6 |
| 5 | 107.76 | 270.82 | 19.08 | 7.59 | 0.43 | 2.69 | 131.38 | 47.62 | 41.2 | 99.7 |
| 6 | 139.95 | 272.01 | 14.64 | 7.56 | 0.28 | 2.52 | 127.83 | 48.67 | 54.5 | 99.8 |
| 7 | 119.33 | 272.38 | 17.19 | 7.56 | 0.63 | 4.75 | 129.12 | 49.82 | 39.6 | 82.5 |
| 8 | 175.79 | 280.95 | 11.66 | 7.33 | 0.31 | 9.84 | 129.71 | 50.63 | 50.8 | 60.8 |
| 9 | 158.08 | 273.86 | 13.00 | 7.52 | 0.24 | 6.06 | 131.21 | 51.62 | 63.7 | 77.2 |
| 10 | 225.31 | 277.85 | 9.09 | 7.41 | 0.42 | 2.41 | 132.25 | 53.07 | 60.5 | 100.9 |
| **AVG** | **160.11** | **264.50** | **14.33** | **7.80** | **0.44** | **5.26** | **129.86** | **48.51** | **52.4** | **85.4** |

## Key Findings

- **Merge Time (Radium wins 10/10):** **0.44 s** avg vs IDM's **5.26 s** avg (**11.95× faster**).
- **Average CPU (Radium wins 9/10):** **52.4%** (Radium) vs **85.4%** (IDM) — **38.6% lower**.
- **Peak Speed:** Radium peaked at **315.27 MB/s** (Round 1) vs IDM's **280.95 MB/s**.
- **Raw Avg Speed (back-to-back):** **160.11 MB/s** (Radium) vs **264.50 MB/s** (IDM).
- **Peak RAM:** **129.86 MB** (Radium) vs **48.51 MB** (IDM).

## Reproducing

```bash
python benchmarks/bench_server.py --mode raw
python benchmarks/bench_runner.py --app radium --label run_1 --trigger --clean-before
python benchmarks/bench_runner.py --app idm --label run_1 --trigger --clean-before
```
