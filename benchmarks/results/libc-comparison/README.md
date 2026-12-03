# Comparison with native glibc

## Objective and method

Quantify the cost of the current allocator's release design relative to the default native glibc allocator. The benchmark is not intended to prove universal compatibility or superiority.

The same `benchmarks/libc_comparison.c` executable was compiled with GCC, `-std=c11 -O2 -UNDEBUG -fno-builtin -Wall -Wextra -Werror`. Native runs used the default allocator; HMM runs used `LD_PRELOAD` with the release library. `compare_libc.py` clears inherited loader and malloc-tuning variables and alternates the execution order.

- 256 slots and 100,000 primary operations per execution.
- Fixed PRNG seed 12345 per workload; five trials per allocator.
- Small: 1–256 bytes. Mixed: predominantly 1–256 bytes, with larger requests up to 8192 bytes. Bimodal: 16–128 or 4096–8192 bytes.
- Empty slots receive malloc or calloc; occupied slots are freed or resized. Cleanup operations are not counted in the 100,000 primary operations.
- Allocation latency combines malloc and calloc; the reported per-operation values are medians of five per-run arithmetic means.
- Data patterns, alignment, zero initialization and realloc preservation are asserted. The runner checks matching operation counts.
- Peak RSS is recorded using GNU time when available.

The recorded workload used the production implementation after `25ce01d`. Commit `48ad40a` added the benchmark and data; `76645cb` normalized CSV line endings without changing values. The original environment manifest was not captured alongside this run.

## Results

All 30 executions passed (3,000,000 primary operations in total). Raw observations: [raw-results.csv](raw-results.csv).

### Latency (nanoseconds)

| Workload | Operation | glibc | HMM | HMM / glibc |
|---|---|---:|---:|---:|
| Small | Allocation | 71.67 | 831.20 | 11.60 |
| Small | Reallocation | 149.21 | 859.52 | 5.76 |
| Small | Free | 74.15 | 736.88 | 9.94 |
| Mixed | Allocation | 155.45 | 1270.09 | 8.17 |
| Mixed | Reallocation | 213.79 | 1463.73 | 6.85 |
| Mixed | Free | 85.99 | 989.13 | 11.50 |
| Bimodal | Allocation | 125.94 | 899.68 | 7.14 |
| Bimodal | Reallocation | 143.78 | 897.51 | 6.24 |
| Bimodal | Free | 59.85 | 529.11 | 8.84 |

### Workload time and RSS

| Workload | glibc time (s) | HMM time (s) | Time ratio | glibc RSS (KiB) | HMM RSS (KiB) |
|---|---:|---:|---:|---:|---:|
| Small | 0.035 | 0.103 | 2.97 | 7544 | 7644 |
| Mixed | 0.119 | 0.242 | 2.04 | 7536 | 7764 |
| Bimodal | 0.174 | 0.240 | 1.38 | 7472 | 7528 |

Workload times are rounded to the recorded terminal summary precision; the raw CSV is authoritative. Ratios were computed from unrounded measurements.

## Interpretation

HMM has higher per-operation latency and higher overall execution time in all three workloads. Differences in overall time are smaller than differences in individual operations because the benchmark also performs data operations and checks. The global mutex, validated free-list traversal, independent block index and break management are plausible contributors, but their individual costs were not isolated through profiling.

The reported RSS values cannot justify a claim of nearly equal heap efficiency. They measure process-wide resource use and may be influenced by the launching process.

## Limitations

This is a synthetic single-threaded experiment with one deterministic seed, limited live allocation count and sizes at most 8192 bytes. Aligned allocations and multithreaded scaling are not measured. Timings include clock overhead. Results vary across machines, compiler versions and system load. The implementation prioritizes project constraints, correctness, maintainability and diagnostics rather than matching production allocator throughput.

Reproduction: see [benchmark guide](../../README.md).
