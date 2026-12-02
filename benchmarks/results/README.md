# Realloc Optimization Benchmark

## Methodology

- Baseline commit: 74c4ec7
- Optimized commit: ab40868
- Platform: Linux x86-64
- Compiler: GCC
- Optimization level: -O2
- Canaries: Disabled
- Free-memory poisoning: Disabled
- Thread synchronization: Enabled
- Trials: 7 per allocator version
- Iterations: 2,000 per scenario per trial
- Reported timing: Median of the seven trial means
- Total timed realloc operations: 84,000

Both implementations were compiled using identical compiler
flags and the same benchmark source.

The benchmark measures realloc execution time, pointer
preservation and program-break changes.

All data integrity, heap integrity and cleanup assertions passed.

## Results

Adjacent block growth improved by 3.31x.

Trailing allocation growth improved by 1.87x.

Both optimized growth scenarios preserved the original pointer
in every measured iteration.

Trailing growth required 4,096 fewer bytes of heap expansion.

Trailing shrinking reclaimed 32,768 bytes at the cost of
increased execution time due to block management and heap trimming.

Program-break measurements represent managed arena growth and
reclamation rather than total process memory consumption.

These results characterize the selected workloads and should not
be interpreted as universal allocator performance guarantees.
