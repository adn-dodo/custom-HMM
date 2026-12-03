# Running the tests

The test scenarios, their purpose, logic and expected results are documented in comments directly above the relevant functions or cases in `test/` and `verification/`. Assertions and process exit statuses determine the actual results. Do not treat a comment as a test result.

Run these targets from the repository root:

| Command | Scope |
| --- | --- |
| `make test` | Basic regression (`test/main.c`) |
| `make verify` | Focused correctness, metadata, protection, realloc, thread and system-call failure tests |
| `make verify-libc` | Libc interface checks with release and debug libraries |
| `make verify-stress` | Deterministic randomized operations in both profiles |
| `make verify-ubsan` | Randomized workload with undefined-behavior instrumentation |
| `make verify-concurrent` | Concurrent ownership transfer and inspection in both profiles |
| `make verify-tsan` | Concurrent core-only workload with ThreadSanitizer |
| `make verify-applications` | Native and preloaded application comparisons |

The release profile disables canaries and poisoning; debug enables both. Focused tests may enable only the feature they exercise. Run via the Makefile to select the intended flags, wrappers, timeouts and preload libraries. Expected corruption tests require the exact allocator diagnostic and SIGABRT. Sanitizer success applies to the instrumented executions, not every possible workload.

For historical measurements and reproduction instructions, see [benchmarks](../benchmarks/README.md). Benchmarks measure selected workloads; they do not replace correctness qualification.
