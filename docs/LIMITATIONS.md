# Limitations and scope

The allocator is a Linux educational implementation with tested behavior under specified workloads. This document separates constraints, deliberate trade-offs and unresolved weaknesses. See [testing](TESTING.md) for coverage and [design decisions](DESIGN_DECISIONS.md) for the reasons behind the choices.

| Area | Limitation | Consequence / handling |
|---|---|---|
| Backend | Real `sbrk()` requires exclusive program-break ownership while the arena is active. External `brk`/`sbrk` changes or unrelated libc heap users are unsupported. | Break checks reject mismatches on growth/trim; they cannot synchronize external users or make hostile concurrent changes safe. |
| Reclamation | Only trailing free storage can be returned through negative `sbrk()`. | Internal holes are reused but not independently released to the OS. |
| Growth policy | Fixed 4096-byte chunks, 8192-byte partial-trim threshold. | Not necessarily system page size or optimal tuning; batching can retain spare storage. |
| Fit policy | LIFO First Fit performs linear searches and is order-dependent. | Higher sampled fragmentation in the measured comparisons; retained for measured allocation latency and simplicity. |
| Aligned allocation | Conservative worst-case extra capacity is requested before selecting a candidate. | May bypass an already suitably aligned smaller free block and trigger avoidable growth or failure. No optimization was added during simplification. |
| Metadata | 16-byte header and 32-byte minimum release block are ABI-dependent. | Small requests incur rounding; index mapping and debug guards add separate overhead. |
| Bitmap capacity | Geometric capacity does not decrease with partial trimming. | Retained mapping may exceed the current theoretical requirement; complete arena release attempts to free it. |
| Mapping failure | If unmapping the old bitmap and cleanup of the replacement both fail, the replacement mapping may leak. | Documented unresolved corner case; individual injected failures were tested. |
| Protection | Independent bitmap and checks are not cryptographic integrity or memory isolation. | Cannot detect all invalid pointers, coordinated corruption, reads, use-after-reallocation or unobserved writes. Debug diagnostics also miss writes that preserve expected bytes. |
| Synchronization | One global mutex protects allocator internals only. | Serialized calls limit scalability; caller must synchronize shared data and lifetimes. No async-signal safety or reentrant-use guarantee. |
| Fork | No allocator-specific `pthread_atfork` handling. | A multithreaded child can inherit a locked mutex. Do not allocate in the child between multithreaded `fork()` and `exec`; follow the platform's async-signal-safe restrictions. |
| Interface | GNU/glibc-oriented allocation wrappers cover the tested family, not every allocator extension. | No guarantee for `mallopt`, `mallinfo`, `malloc_stats`, other internal/legacy interfaces, all dynamic loading arrangements or mixing allocators. `LD_PRELOAD` is not a universal interposition mechanism. |
| Portability | Linux, GCC/GNU tooling, ABI-dependent alignment and POSIX threads. | `sbrk()` is legacy, removed from POSIX.1-2001; no cross-platform or 32-bit qualification claim. |
| Diagnostics | Full validation uses a physical traversal for each free-list entry. | Potential quadratic work, deliberately reserved for tests or quiescent diagnostics. |
| Performance | Historical glibc comparison showed slower HMM operation latency; no new performance study after simplification. | Do not infer parity with native glibc or treat old timing results as final-revision measurements. |
| Verification | Finite deterministic tests, synthetic workloads, selected real applications and injected failures. | No proof of universal correctness. UBSan does not detect all invalid memory access; TSan was applied to core-only tests, not unrestricted interposition. |

## Future investigations (not required for this version)

Alignment-aware free-list searching, tuning growth and trim thresholds, size classes, concurrency scalability, systematic portability testing and stronger protection are possible extensions. Each would require a specific goal, an alternative comparison and regression qualification. The current design intentionally avoids speculative complexity. Do not add new features merely to shorten a list of limitations.
