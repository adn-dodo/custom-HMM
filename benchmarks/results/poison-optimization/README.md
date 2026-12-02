# Free-Memory Poison Verification Optimization

## Problem

Python using PYTHONMALLOC=malloc exceeded the 60-second
application compatibility timeout in the debug configuration.

Experiments identified free-memory poison verification
as a major contributor to the performance overhead.

## Implementation

Replace byte-by-byte poison verification with chunk-based
memcmp comparisons using a 256-byte stack buffer.

The entire protected payload remains verified.

No changes were made to block metadata, allocation canaries,
public interfaces or synchronization.

## Results

Python workload: 10,000 objects.
Both canaries and poisoning enabled.
Three trials per configuration.

| Configuration | Median execution time |
|---------------|----------------------:|
| Original -O2  | 36.231 s |
| Improved -O2  | 7.511 s |
| Improved -O0  | 11.167 s |

Speedup: 4.82x
Execution time reduction: 79.27%

The original -O0 configuration exceeded the 60-second
timeout and was excluded from repeated measurements.

## Correctness

- Poison verification boundary tests passed.
- Functional regression tests passed.
- Randomized stress tests passed.
- UBSan and ThreadSanitizer tests passed.
- Concurrent stress tests passed.
- All 36 application compatibility comparisons passed.
- Block header remains 16 bytes.

## Limitations

Poison verification remains O(n) in the protected
payload size. Results are specific to the tested workload
and hardware.

The optimization does not expand existing protection
coverage or guarantee detection of every use-after-free.
