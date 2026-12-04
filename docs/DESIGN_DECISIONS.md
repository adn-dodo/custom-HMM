# Design decisions

This document explains why the current HMM is organized as it is. The target is a maintainable Linux educational allocator using real positive and negative `sbrk()` for managed allocation storage, with integrity checks, synchronized operations and tested libc interposition. It is not intended to match every capability or the performance of glibc.

The decisions below distinguish project constraints, architectural reasoning and measured comparisons. The reported measurements are historical experiments on the development machine, not general performance guarantees. See [benchmarks](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/README.md) and [testing](TESTING.md) for evidence and reproduction.

## 1. Heap backend — real `sbrk()`

**Problem.** The allocator must acquire and return actual heap storage, including satisfying the required program-break patterns.

**Decision.** Use positive `sbrk()` for growth and negative `sbrk()` for reclamation. `heap.c` tracks the initial break, current managed break and last physical block. Initial alignment padding is included in full reclamation. Growth and trimming check the real break against the tracked break.

**Alternatives.** A fixed array would simulate a heap rather than implement the required behavior. An entirely `mmap()`-backed allocator could release independent regions, but would not meet the project requirement.

**Trade-off.** Only trailing free storage can be returned through `sbrk()`. Internal holes remain available for reuse. The allocator assumes exclusive control over changes to the process break; checking the break is not a synchronization mechanism for external users of `sbrk()`.

**Evidence.** The three `break_patterns` scenarios pass, as do full restoration, partial trimming and injected positive/negative `sbrk()` failure tests.

## 2. Heap growth and trimming policy

`HEAP_CHUNK_SIZE` is 4096 bytes. Growth rounds the required additional storage up to this unit; an existing free tail is extended when possible. Partial trimming releases whole units only when at least 8192 bytes can be returned, while preserving a valid free remainder if one remains. Full release of a completely free arena bypasses this threshold.

The alternative is to grow or shrink for each individual request. Batching is intended to reduce frequent break changes and repeated growth immediately following a free. Conversely, retaining a small free tail can increase the managed heap footprint. A 4096-byte unit is a fixed implementation choice, not a runtime query of the operating-system page size. The two-chunk threshold is a heuristic, not an experimentally optimal setting; no systematic threshold sweep was performed.

## 3. Physical block representation

The header contains two fields: `sizeAndFlags` and `previousPhysical`. Sizes are multiples of `_Alignof(max_align_t)`; the low bit of the size represents free state and other low bits are reserved. The next physical block is calculated from the header address, header size and payload capacity. A previous-block pointer permits backward coalescing without walking the whole heap.

On the tested x86-64 ABI the aligned header occupies 16 bytes, down from 48 bytes. Packing the flags avoids a separate status field. Retaining the previous physical pointer avoids a backward search or a separate footer. Alternatives include boundary tags in footers, storing both physical links, or maintaining all block information externally. These would change the metadata overhead, lookup cost or complexity.

The design trades compactness for stricter invariants: block sizes must be aligned and valid, and a split or merge must maintain the successor's previous link and the independent bitmap. The exact byte counts depend on the ABI.

## 4. Explicit free list and payload reuse

**Decision.** Maintain an intrusive doubly linked list of free blocks only. Store its two pointers in the first bytes of a freed block's payload, not in every block header.

A physical-chain search would inspect allocated as well as free blocks. A singly linked free list would need a predecessor search or extra bookkeeping when removing an arbitrary block. A doubly linked list supports constant-size link updates when the selected block and links are known; validation adds work, and locating a candidate is still a separate search.

The freed payload is no longer available to the caller, so using its first bytes as `FreeLinks` avoids charging two additional pointers to every live allocation. Upon reuse the links cease to be live metadata. The minimum aligned payload must hold both links: 16 bytes on the tested ABI. Thus the smallest release block occupies 32 bytes, including the 16-byte header. This reduces overhead for common small requests, but requests below the minimum still incur internal rounding.

| Request | Original managed growth (1000 allocations) | Compact layout | Reduction |
|---:|---:|---:|---:|
| 1 B | 65536 B | 32768 B | 50% |
| 16 B | 65536 B | 32768 B | 50% |
| 32 B | 81920 B | 49152 B | 40% |
| 64 B | 114688 B | 81920 B | 28.57% |
| 128 B | 180224 B | 147456 B | 18.18% |
| 1024 B | 1073152 B | 1040384 B | 3.05% |

Historical baseline: `b575676`; compact layout: `e2992c4`. Managed growth excludes independent bitmap mapping and is not process RSS. The current memory benchmark reproduces the compact values. These measurements describe batches of equal-sized requests, not arbitrary mixed workloads.

## 5. Allocation strategy — LIFO First Fit

**Decision.** Insert freed blocks at the front of the free list and select the first block with sufficient capacity. It is First Fit in list order, not necessarily increasing address order.

**Alternatives actually evaluated.** Best Fit searches for the smallest suitable block; bounded Best Fit limits its additional search after finding a suitable block. Segregated bins or size trees are possible future architectures, but were not implemented or benchmarked here.

| Workload | First Fit allocation (ns) | Best Fit (ns) | Bounded Fit (ns) | Peak arena First / Best / Bounded (B) |
|---|---:|---:|---:|---|
| Small | 565.52 | 1902.47 | 1428.05 | 20480 / 16384 / 16384 |
| Mixed | 632.85 | 2611.63 | 1493.01 | 200704 / 167936 / 176128 |
| Bimodal | 671.81 | 3070.55 | 1569.47 | 372736 / 339968 / 344064 |

All variants used the same metadata, coalescing, protection and locking. The experiment used three workloads, three seeds, five trials per strategy and 128 slots. These are medians of recorded measurements, not predictions for other programs.

Best Fit and bounded Best Fit reduced measured peak managed heap size and sampled external fragmentation. However, they increased allocation latency; the bounded variant cost about 2.34–2.53 times as much per allocation as First Fit in these workloads. First Fit was retained to prioritize latency and simplicity.

**Known cost.** In the controlled fragmentation experiment, requesting 480 bytes and then 4000 bytes caused an extra 4096 bytes of growth when the 4096-byte free block was encountered first, compared with zero growth when the 512-byte block came first. First Fit is order-dependent and its worst-case search is linear in the number of free blocks. It is not universally superior.

Full methodology and experimental patches: [strategy evaluation](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/results/fit-strategies/README.md).

## 6. Splitting and immediate coalescing

A selected free block is split only when the remainder can hold a complete aligned header and minimum payload. Otherwise the caller receives the entire block capacity. Free merges with free physical neighbors immediately, then inserts the result into the free list and considers trimming.

The alternative is delayed coalescing, potentially making free faster but requiring later consolidation and permitting adjacent free blocks to persist. Immediate coalescing simplifies the stable-state invariant: there must be no adjacent free physical blocks. It also makes a larger contiguous region immediately reusable. The cost is extra unlinking, bitmap updates, and possibly poison scanning during deallocation.

Tests explicitly cover splitting, reuse, forward and backward merging, absorbed bitmap entries and valid minimum-size remainders. This choice is based on architectural reasoning and correctness tests rather than a separate immediate-versus-delayed timing study.

## 7. Independent block index

Trusting the header recovered by subtracting `HEADER_SIZE` from a caller-provided pointer would allow interior or foreign pointers to be mistaken for valid blocks. A full physical traversal provides a useful reference check but becomes expensive on large heaps.

The current design stores two bits per aligned position relative to the aligned heap start, in a separate anonymous `mmap()` region:

| Bits (allocation, registration) | Meaning |
|---|---|
| 00 | Unregistered |
| 01 | Registered free block |
| 11 | Registered allocated block |
| 10 | Invalid encoding |

For an aligned arena of `H` bytes and alignment `A`, logical bitmap bytes required are `ceil(ceil(H/A)/4)`. At 16-byte alignment, two bits per slot correspond to approximately 1.5625% of the arena before capacity rounding. The actual mapping starts at 4096 bytes and grows geometrically. Partial trimming does not shrink it; full release unmaps it. It is therefore incorrect to claim that actual bitmap overhead is always 1.5625%.

`findIndexedBlockByPayload()` checks bounds, alignment, registration, allocation-state agreement and local physical consistency; the index does not by itself validate every byte of metadata. Lookup avoids a full physical-chain walk. Full diagnostic `validateHeap()` remains more expensive.

The bitmap uses `mmap()` rather than the managed heap to avoid recursion, circular dependence on the allocator being validated, and disturbance of program-break measurements. User allocation storage still uses real `sbrk()`. A mapping is separate from the arena but is not a security boundary against arbitrary writes.

**Evidence.** Unit, lifecycle, reference-lookup comparison, corruption and fault-injection tests cover registration, split/merge transitions, expansion, partial/full trimming and state disagreement. Replacement failure retains the old index; a fatal cleanup failure aborts rather than proceeding with an inconsistent state. If both unmapping attempts during replacement fail, the temporary mapping may leak; this limitation remains.

## 8. In-place realloc

Reallocation first checks whether the current capacity is sufficient, then attempts growth into a free successor or directly at the tail. It falls back to allocating and copying only if in-place growth is unavailable. Shrinking may split a remainder, coalesce with a free successor and trim the tail.

Always allocating and copying is simpler but may require unnecessary additional storage and data movement. In-place resizing increases the number of state transitions and requires careful failure handling; the original allocation remains valid if a nonzero request fails.

| Scenario | Baseline median mean (ns) | Improved (ns) | Observed outcome |
|---|---:|---:|---|
| Adjacent growth | 1167.06 | 352.60 | 3.31x speedup; pointer preservation 0% to 100% |
| Tail growth | 4356.43 | 2335.64 | 1.87x speedup; 4096 B less growth |
| Tail shrink | 86.16 | 5267.77 | Slower; 32768 B returned instead of none |

Baseline `74c4ec7`, improved `ab40868`; seven trials per variant. The shrink result deliberately exposes a trade-off: reclaiming memory costs time. See [realloc experiment](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/results/README.md). The eleven consolidated resizing scenarios verify these paths independently of timing.

## 9. Synchronization — one global mutex

`allocatorApi.c` acquires a statically initialized `pthread_mutex_t` at public operation boundaries. Internal unlocked functions can call one another without acquiring the same mutex recursively. All changes to the physical chain, free list, bitmap and tracked break are within the same critical section when called through the API.

Multiple arenas, per-bin locks and per-thread caches could improve scalability, but would complicate ownership transfer, coalescing and exclusive program-break management. They were not evaluated quantitatively. A global lock is a deliberately conservative, maintainable choice for this project.

The trade-off is serialized allocator work even for unrelated allocations. It protects allocator metadata, not concurrent application accesses to the same user buffer. Internal diagnostic calls require exclusive access. No async-signal-safety or general multithreaded fork safety is provided. A child may inherit a mutex locked by a vanished thread.

Evidence includes mixed interleavings, cross-thread ownership transfer, eight-thread stress tests and core-only TSan runs. Passing these tests does not prove absence of all possible races.

## 10. Protection and build profiles

Both release and debug maintain the bitmap, check local metadata and validate free-list links. Debug additionally enables canaries and free-memory poisoning.

- **Canaries:** a value derived from the block address and requested size is placed directly after the requested bytes; a size trailer at the end of the payload records the requested size. On the tested ABI the guard reserves 16 bytes before alignment. It detects certain overwrites when checked, not at the moment of the write. It is a diagnostic, not a cryptographic secret.
- **Poisoning:** fill the free payload beyond the intrusive links with `0xDD`, check it before relevant reuse and heap modifications. It cannot detect reads, identical-value writes, all corruption of links, or stale pointers after reallocation of the same address. A free payload containing only links has no separate poison region.
- **Fail-fast:** detected corruption emits a fixed diagnostic and aborts. Attempting to continue could compound an inconsistent state. Ordinary allocation failure returns `NULL` instead.

A release build (`-O2`) avoids the guard and poison costs; debug (`-O0 -g3`) enables both. This is a configuration trade-off, not two unrelated allocators. The 256-byte chunked `memcmp()` optimization retained poison coverage and reduced the median 10,000-object Python workload from 36.231 s to 7.511 s at identical `-O2` flags with both protections enabled (4.82x; three trials). The earlier unoptimized debug build exceeded the 60-second timeout. See [poison experiment](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/results/poison-optimization/README.md).

## 11. Aligned allocation and libc interface

A separate wrapper layer translates libc requests into the core operations and provides libc-specific failure, alignment, zero-size and errno semantics. Aligned allocations may split a leading free prefix and trailing remainder; freeing the returned pointer uses the same core deallocation path.

The design avoids separate user-pointer formats or hidden alignment-offset records. It conservatively searches for a block with space for the worst-case alignment adjustment. That can skip a smaller block which already meets the requested alignment, causing avoidable growth or failure. This is a known efficiency limitation.

The extension was motivated by the original Rust-based `sort` failure: the ordinary four malloc functions were not enough to cover its allocation paths. Verification subsequently checked 60 alignment/size combinations, 12 interposed libc allocation symbols, native glibc `reallocarray` delegation and 18 application workloads in both profiles.

The compatibility claim is limited to tested interfaces, application paths and environments; not all libc-internal allocation paths, language runtimes or allocator mixing are supported.

## 12. Why not reproduce glibc?

The native allocator is highly optimized for general-purpose workloads. Our requirements emphasize real break management, understandable metadata, protection and reproducible correctness. The comparison is deliberately against native glibc with default configuration, using the same executable and requests.

The measured release workload slowdown was 2.97x (small), 2.04x (mixed) and 1.38x (bimodal). Individual allocation and deallocation latencies differed more. The exact contribution of locks, checks, traversal and system calls was not isolated through profiling. Process peak RSS is not an allocator-only footprint measurement.

Retaining the current design is a scope decision, not an assertion that its performance is optimal. See [libc comparison](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/results/libc-comparison/README.md).

## 13. Applying the software design references

*Clean Code* (Robert C. Martin) informs the use of meaningful names, focused functions, separation of responsibilities, explicit error handling and readable tests. For example, `heap.c`, `freeList.c`, `blockIndex.c` and `allocatorApi.c` each have a distinct role; the consolidated realloc test suite shares setup logic without discarding scenarios.

*Head First Design Patterns* (Eric Freeman and Elisabeth Robson) informs separation of varying behavior, encapsulation and keeping client-facing interfaces independent of internal implementation. The libc wrappers adapt the core to another interface; the public synchronized layer hides the internal unlocked operations. These are applications of design principles and adapter-like/facade-like responsibilities, not claims that the project implements formal object-oriented patterns or that either book prescribes these allocator algorithms.

The design avoids adding abstractions solely to name a pattern. A fixed strategy and a simple lock remain appropriate unless requirements or evidence justify additional complexity.
