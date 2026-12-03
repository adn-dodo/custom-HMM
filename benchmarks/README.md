# Benchmarks

This directory contains performance and design experiments. They complement, but do not replace, the [correctness verification suite](../docs/TESTING.md). All comparisons are workload-specific; timings include the stated measurement overhead and are not service-level guarantees.

## Experiment index

| Program | Question addressed | Recorded evidence |
|---|---|---|
| `memory_benchmark.c` | How much managed heap is needed for batches of equal-sized requests? | [Memory layout comparison](#compact-metadata) |
| `performance_benchmark.c` | How do allocation, free and fragmented workloads scale at selected block counts? | [Current measurements](#indexed-validation-performance) |
| `fragmentation_benchmark.c` | Can the order of the free list affect later heap growth? | [Strategy evaluation](results/fit-strategies/README.md) |
| `fit_strategy_benchmark.c` | Is the lower fragmentation of alternative fit strategies worth the latency? | [Strategy evaluation](results/fit-strategies/README.md) |
| `realloc_benchmark.c` | What is gained or lost by in-place resizing and tail reclamation? | [Realloc optimization](results/README.md) |
| `libc_comparison.c`, `compare_libc.py` | How does the release allocator compare with native glibc? | [Libc comparison](results/libc-comparison/README.md) |
| `verification/application_compatibility.py` (repository root) | Does the poison optimization restore Python compatibility within the timeout? | [Poison optimization](results/poison-optimization/README.md) |

## Running the current benchmarks

Run from the repository root on Linux with GCC, Make and Python 3.

```sh
make benchmark
make performance
```

For the other three core-only experiments, compile with assertions enabled, identical release options, and without `heapWrappers.c`. The program may use the system libc for reporting, so it must not perform unrelated libc heap allocation while HMM owns the program break.

```bash
(
    set -e
    mkdir -p build
    core_sources=()
    for source in src/*.c; do
        if [ "$source" != src/heapWrappers.c ]; then
            core_sources+=("$source")
        fi
    done
    for name in fragmentation_benchmark fit_strategy_benchmark realloc_benchmark; do
        gcc -pthread -Iinc -Isrc -std=c11 -Wall -Wextra -Werror \
            -O2 -UNDEBUG -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0 \
            "benchmarks/$name.c" "${core_sources[@]}" -o "build/$name"
        "./build/$name"
    done
)
```

These run the current First Fit implementation, not the alternative fit variants or historical baseline. They print results without overwriting the archived CSVs. The benchmarks are compiled from their new paths; references to `verification/` in historical revisions refer to the original locations.

## Compact metadata

The batch test makes 1000 live allocations of each request size, checks alignment/data, counts break increases and checks complete release. Compare managed break growth with requested bytes. Neither separate bitmap memory nor process RSS is included in that metric.

| Request (B) | Baseline growth (B) | Compact/current growth (B) | Compact efficiency |
|---:|---:|---:|---:|
| 1 | 65536 | 32768 | 3.05% |
| 16 | 65536 | 32768 | 48.83% |
| 32 | 81920 | 49152 | 65.10% |
| 64 | 114688 | 81920 | 78.12% |
| 128 | 180224 | 147456 | 86.81% |
| 1024 | 1073152 | 1040384 | 98.43% |

Historical revisions: `b575676` (48-byte header) and `e2992c4` (16-byte header). On the current Linux x86-64 development machine the compact values were reproduced after moving the source. Use identical benchmark source and compiler flags for a historical comparison.

## Indexed validation performance

`performance_benchmark.c` measures allocation, free and fragmented workloads for 1000, 2000 and 4000 blocks. Earlier experiments compared a full-traversal protection variant with indexed protection. The indexed approach substantially reduced traversal overhead in that experiment; it should not be described as faster than the original allocator without protection.

Latest post-move run (single measurement, milliseconds):

| Blocks | Allocation | Free | Fragmented workload |
|---:|---:|---:|---:|
| 1000 | 0.257 | 0.276 | 1.505 |
| 2000 | 0.582 | 0.692 | 4.421 |
| 4000 | 1.231 | 1.180 | 4.721 |

All data and complete-release checks passed. This is a smoke measurement, not a repeated statistical comparison. Do not compare single measurements from different sessions as if the environment were controlled.

## Historical experiments

To reproduce a historical comparison, export or check out the referenced revisions into separate temporary directories; do not switch the active development tree or overwrite stored evidence. Compile identical benchmark code against each version with identical compiler flags. Historical benchmark sources may be obtained with `git show <revision>:verification/<benchmark>.c`.

For fit strategies, the recorded patches in `results/fit-strategies/` apply to the historical baseline `bd21feb`. Apply each patch to a separate copy of that baseline and run the same deterministic benchmark source. The current production strategy is First Fit; the alternatives are not supported production build profiles.

For realloc, compare `74c4ec7` and `ab40868` using the same `realloc_benchmark.c`, seven trials per configuration. For poison verification, compare the baseline identified in `results/poison-optimization/baseline-commit.txt` with the same baseline plus the recorded optimization patch. Keep both protection options enabled and match optimization flags within each comparison. Run the Python workload with `PYTHONMALLOC=malloc` and compare output with the native execution. The 60-second timeout is a censored observation, not a completed execution time.

## Native libc comparison

```sh
make release
gcc -std=c11 -Wall -Wextra -Werror -O2 -UNDEBUG -fno-builtin \
    benchmarks/libc_comparison.c -o build/libc_comparison
python3 benchmarks/compare_libc.py
```

The runner writes `results/libc-comparison/raw-results.csv`. To preserve the checked-in historical measurements, run it in a separate worktree or save the original CSV before running it. The same executable is used in both profiles; only the HMM profile preloads the release library.

## Interpreting measurements

- Managed growth is the change in program break for the HMM arena, not resident physical memory.
- Payload efficiency in the batch test is requested bytes divided by managed growth.
- Sampled external fragmentation is `1 - largest_free_payload / total_free_payload`, with zero contribution when no free payload exists.
- Sampled internal fragmentation in the strategy benchmark uses requested bytes versus reported payload capacity; it excludes headers and bitmap storage.
- Operation latency measurements include timing overhead; overall workload duration also includes data initialization and verification.
- GNU `time` peak RSS covers the process, not just the allocator, and may include effects from the launching process. It does not establish equivalent heap footprints.
- Historical results retain their original provenance. A later system-information capture is not proof of the exact original runtime environment.
