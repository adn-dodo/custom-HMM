# Allocation Strategy Evaluation

## Objective

Evaluate whether replacing the existing LIFO First Fit
strategy improves memory utilization sufficiently to
justify additional allocation latency.

## Baseline

Commit: bd21feb

## Evaluated strategies

- First Fit
- Best Fit
- Bounded Best Fit with an eight-entry search window

All strategies retain the same block metadata, physical
block organization, coalescing, heap protection and mutex.

## Methodology

- GCC, -O2
- Release configuration
- 128 allocation slots
- 16,384 operations per workload and seed
- Three deterministic seeds
- Three workload distributions
- Five trials per strategy
- 2,211,840 operations across all strategies,
  excluding cleanup
- Reported metrics are medians across trials and seeds

## Results

| Workload | Strategy | Alloc (ns) | Peak heap (B) | External fragmentation |
|----------|----------|-----------:|--------------:|-----------------------:|
| Small | First Fit | 565.52 | 20480 | 77.68% |
| Small | Best Fit | 1902.47 | 16384 | 37.95% |
| Small | Bounded Fit | 1428.05 | 16384 | 43.12% |
| Mixed | First Fit | 632.85 | 200704 | 85.00% |
| Mixed | Best Fit | 2611.63 | 167936 | 51.37% |
| Mixed | Bounded Fit | 1493.01 | 176128 | 60.99% |
| Bimodal | First Fit | 671.81 | 372736 | 86.68% |
| Bimodal | Best Fit | 3070.55 | 339968 | 67.87% |
| Bimodal | Bounded Fit | 1569.47 | 344064 | 71.26% |

## Design Decision

Retain First Fit in the current implementation.

Best Fit and Bounded Best Fit improve memory utilization
but introduce significant allocation latency.

The experimental implementations are preserved as patches
for reproducibility and future investigation.

## Limitations

The benchmark uses synthetic, single-threaded workloads
with a limited number of simultaneously live allocations.

Realloc and aligned allocation workloads are excluded.

External fragmentation is a sampled indicator rather than
a complete measure of allocator quality.

Results do not establish universal superiority of any
allocation strategy.

## Correctness

All benchmark assertions passed, including alignment,
data preservation, heap integrity and complete heap release.
