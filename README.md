# Custom Heap Memory Manager (HMM)

A Linux heap allocator written in C, developed from the original HMM project skeleton. It manages allocation storage using real positive and negative `sbrk()` calls. The goal is to understand allocator internals and build a maintainable, compact, tested implementation — not to reproduce every feature of glibc.

## Features

- First Fit allocation using an explicit doubly linked free list, block splitting, immediate coalescing and trailing heap reclamation.
- Compact metadata: a 16-byte aligned block header and 32-byte minimum release block on the tested x86-64 ABI. Free-list links occupy freed payload space.
- In-place realloc shrinking and expansion, including expansion of the trailing allocation or a trailing free neighbor.
- Independent bitmap for block membership and allocation-state checks; validated physical and free-list links in both profiles.
- Optional allocation canaries and freed-memory poisoning in the debug profile.
- Global mutex protecting allocator operations, and tested libc interposition, including aligned allocation interfaces.

## Build and run

Use Linux with GCC, GNU Make, pthread support, GNU coreutils (`timeout`), and Python 3 for application verification. Additional applications and sanitizer-capable GCC are needed for the corresponding extended tests.

```sh
make                 # build static library and regression executable
make test            # execute basic regression tests
make release         # optimized static and shared libraries
make debug           # diagnostic static and shared libraries
```

| Profile | Artifacts | Protection |
|---|---|---|
| Default (`make`, `make shared_lib`) | `build/lib/libhmm.a`, optional `build/lib/libhmm.so` | Structural and bitmap checks; no canaries or poison by default |
| Release | `build/release/lib/libhmm.a`, `build/release/lib/libhmm.so` | Same structural checks, `-O2` |
| Debug | `build/debug/lib/libhmm.a`, `build/debug/lib/libhmm.so` | Structural checks, canaries and poison, `-O0 -g3` |

The default build also creates `build/hmm_test`. Use `make clean` before changing build flags for an existing build directory.

## Custom API

Declared in [`inc/Hmm.h`](inc/Hmm.h):

| Function | Behavior |
|---|---|
| `HmmAlloc(size)` | Return aligned storage, or `NULL` on failure or zero request. |
| `HmmFree(ptr)` | Release a live allocation, coalesce and consider trimming; `NULL` is a no-op. Preserves `errno`. |
| `hmmCalloc(nmemb, size)` | Reject multiplication overflow; allocate and zero the requested bytes. Zero total returns `NULL`. |
| `hmmReAlloc(ptr, size)` | Resize, preserving existing data up to the smaller requested size; `NULL` behaves as allocation; zero size frees a non-null pointer. Failed nonzero resizing preserves the original allocation. |
| `hmmSize(ptr)` | Return payload capacity in release or requested size in debug; `NULL` returns zero. |

Do not use the custom API with unrelated libc heap allocation while HMM owns the program break. A non-null argument to deallocation, resizing or size query must identify a currently live allocation from this allocator. Invalid operations can cause a diagnostic abort; do not depend on detection of all invalid pointers. The custom allocation functions do not promise libc-specific `errno` behavior.

## Libc interposition

The shared library supplies `malloc`, `free`, `calloc`, `realloc`, `posix_memalign`, `aligned_alloc`, `memalign`, `valloc`, `pvalloc`, `malloc_usable_size`, `free_sized` and `free_aligned_sized`. Native glibc `reallocarray` interoperability is tested; HMM does not define its own `reallocarray`.

```sh
make release
LD_PRELOAD="$PWD/build/release/lib/libhmm.so" /usr/bin/ls -la
printf '3\n1\n2\n' | LD_PRELOAD="$PWD/build/release/lib/libhmm.so" sort -n
```

Use the preload for an individual command, not globally in the shell or system. See [architecture](docs/ARCHITECTURE.md#public-interface-and-libc-adapter) for interface differences, and [limitations](docs/LIMITATIONS.md) for unsupported use cases.

## Verification

```sh
make test
make verify
make verify-libc
make verify-stress
make verify-ubsan
make verify-concurrent
make verify-tsan
make verify-applications
```

[Test guide](docs/TESTING.md) explains objectives, scenarios, expected results and reproduction. The application compatibility suite compares exit status, standard output and standard error against native executions. After the simplification refactor, the reported application results were 18/18 release and 18/18 debug. The complete clean-build qualification log for the final submission should be recorded separately; no test suite proves absence of defects.

## Design evidence

The compact-header experiment reduced managed heap growth for 1,000 allocations of 16 bytes from 65,536 to 32,768 bytes. The bitmap occupies independent mapped storage and is not included in those numbers. First Fit was retained after measured comparisons with Best Fit and bounded Best Fit; the latter reduced fragmentation but increased allocation latency. In-place realloc improved measured growth scenarios while tail shrinking traded latency for reclamation. Historical release comparison against glibc showed slower HMM operation latency; the project prioritizes understandable mechanisms and correctness over matching a mature allocator's performance.

## Documentation

| Guide | Purpose |
|---|---|
| [Architecture](docs/ARCHITECTURE.md) | Modules, call paths, invariants and internal contracts |
| [Design decisions](docs/DESIGN_DECISIONS.md) | Requirements, alternatives, measured evidence and trade-offs |
| [Memory layout](docs/MEMORY_LAYOUT.md) | Header fields, free payload links, guards and bitmap calculations |
| [Heap protection](docs/HEAP_PROTECTION.md) | Detection and failure policies |
| [Flowcharts](FLOWCHARTS.md) | Allocation, free, realloc and trimming |
| [Testing](docs/TESTING.md) | Reproducible correctness scenarios |
| [Benchmarks](benchmarks/README.md) | Measurement methodology and historical results |
| [Limitations](docs/LIMITATIONS.md) | Scope and unresolved trade-offs |
| [References](docs/REFERENCES.md) | Design and platform references |

This is an educational Linux allocator. Exclusive program-break ownership is required; the library is not a universally compatible, hardened or production-grade replacement for glibc.
