# Testing and verification

This guide describes the test suite developed from the reviewed `76645cb` source snapshot. The three realloc test files have been consolidated into `verification/realloc_scenarios.c`, preserving all eleven scenarios. Both protection configurations and the full `make verify` target passed on the target Ubuntu machine after consolidation. Re-run the relevant targets after further changes.

## How to run the tests

From the repository root:

| Command | Purpose |
| --- | --- |
| `make test` | Build and execute the basic regression smoke test. |
| `make verify` | Deterministic functional, internal invariant, corruption, realloc, thread and failure-injection tests. |
| `make verify-libc` | Standard allocation interfaces under `LD_PRELOAD`, in both profiles. |
| `make verify-stress` | Single-threaded randomized correctness, both profiles. |
| `make verify-ubsan` | Same randomized workload instrumented with UBSan, both protection configurations. |
| `make verify-concurrent` | Eight-thread stress using custom and libc APIs. |
| `make verify-tsan` | Concurrent workload instrumented with TSan, core API only. |
| `make verify-applications` | Native vs preloaded application output and exit-status comparisons. |
| `make benchmark` / `make performance` | Measurements, not correctness qualification targets. |

Release disables canaries and free-memory poisoning; debug enables both. Some focused tests deliberately enable only the feature being tested. Unless noted otherwise, tests use the default Makefile build directory. Run the relevant make target before executing an individual binary. Core-only tests avoid ordinary libc allocation while the custom heap is live; interposition tests use the replacement API instead. Expected aborts are intentional and should not be confused with a test process failing unexpectedly.

## 1. Basic regression and program break

**`test/main.c` — `build/hmm_test`.** Why: a short smoke test provides useful feedback without running the entire verification suite.

| Function | Scenario | Expected result |
| --- | --- | --- |
| `testHeapTrimming` | Allocate and free batches of 1,024 small, 100 large and two approximately 50 KiB blocks. | Program break returns to its initial value. |
| `testDataIntegrity` | Allocate 100 arrays of 100 bytes and write distinct word patterns. | Every word retains its expected value. |
| `testSmallAllocations` | Twice allocate 100 five-byte objects, fill, check and free them. | All allocations succeed and contents remain intact. |
| `testRealloc` | Grow four initialized 32-bit words to 200 bytes. | Original words survive. |
| `testCalloc` | Allocate twenty 32-bit words with calloc. | All words initially zero; written values can be read back. |

**`verification/break_patterns.c` — `build/break_patterns`.** Why: the allocator is required to use real positive and negative `sbrk()`, not merely simulate heap accounting. Allocate 100 blocks of 1,024 bytes and record actual break changes. The three cases free alternating even indices, all but the final block, or the upper half respectively. The first two retain the break; the third lowers it. Each case checks surviving bytes and finally restores the original break. Chunk growth must occur fewer than 100 times. Previously measured: 106,496 bytes after allocation for all three patterns; after partial free, 106,496, 106,496 and 53,248 bytes respectively, with 26 observed growth changes per pattern. Exact byte measurements describe that run, not portable constants.

**`verification/compact_metadata.c` — `build/compact_metadata`.** Why: tiny requests must remain usable when free-list links occupy the freed payload. `testSmallAllocations` allocates 1,000 one-byte blocks, verifies alignment, reported capacity and distinct bytes, then frees all. `testBidirectionalCoalescing` allocates three 16-byte blocks and a guard; frees first, last, then middle; requests 80 bytes and checks reuse of the first address without corrupting the guard. `testFreeBlockReuse` frees a 16-byte block while its guard remains live and requests 16 bytes again, checking reuse and data. All restore the original break. This suite checks functional consequences of compact metadata; it does not itself measure a 16-byte header or quantify memory savings. Use the memory benchmark for footprint evidence.

## 2. Metadata, pointer validation and protection

The unit tests below exercise different contracts. A bitmap unit test is not redundant with checking the bitmap during a real allocation; neither replaces testing that an invalid public operation actually aborts.

| File / executable (under `build/`) | Scenario and expected result |
| --- | --- |
| `block_index.c` / `block_index` | Reserve storage; register aligned offsets 0, 2×alignment and 4×alignment; reject unaligned, duplicate and out-of-range entries; remove one entry; set allocation-state bits; expand to cover 2 MiB, preserving surviving bits; release and reinitialize. Invalid operations return false, valid states survive expansion, cleanup clears state. |
| `block_index_lifecycle.c` / `block_index_lifecycle` | `testSplittingAndCoalescing`: three 64-byte allocations, free the middle then the first; preserve a free boundary until absorbed, then remove it. `testCompleteTrailingBlockTrim`: allocate a chunk-filling guard and a two-chunk request, free the large block; its boundary disappears. `testPartialTrailingBlockTrim`: use a 64-byte guard and two-chunk request, trim while retaining the tail boundary. `testExpansion`: add a 600 KiB allocation after a 64-byte allocation, retaining original registrations. `testIndexCorruption`: delete a real registration and add a fake interior one; validation rejects each. `testUnalignedInitialBreak`: shift break by one byte, allocate aligned memory, then recover the original break. |
| `heap_integrity.c` / `heap_integrity` | Allocate four 64-byte blocks, free alternating blocks and inject one corruption at a time: impossible size, wrong physical predecessor, adjacent free blocks, missing list head, self-cycle, incorrect tail, invalid successor size/link and reserved flag bits. Diagnostic validation or reference lookup rejects each; restoration recovers valid state. |
| `indexed_lookup.c` / `indexed_lookup` | `testValidAndInvalidPointers`: compare indexed and physical traversal on 1,000 64-byte allocations, null/foreign and interior addresses. `testBlockLifecycle`: distinguish a free boundary from an absorbed or released boundary. `testMetadataCorruption`: reject bad predecessor address/size, successor size/link and missing bitmap registration. The reference traversal deliberately still finds a real block missing from the bitmap. |
| `allocation_state.c` / `allocation_state` | Flip only the header's free flag in each direction; separately change only the bitmap allocation-state bit. Indexed lookup and diagnostics must reject disagreement. Restore state and verify reuse updates the independent bit. |

**`protection_failures.c` — `build/protection_failures`.** Why: diagnostic rejection alone is insufficient; actual API misuse and damaged internal links must trigger fail-fast protection. Each intentional fault runs in a child process. A normal return, a different signal, or an unrelated diagnostic is a failure. The parent requires SIGABRT and the exact allocator diagnostic captured from child stderr. Scenarios: free a foreign pointer, misaligned pointer, aligned interior pointer, already freed block, absorbed block or released-heap pointer; pass an interior pointer to realloc or size query; corrupt free-list next/previous pointers, point a link at an allocated block, break reciprocal links, create a self-loop, corrupt unlink, or invalidate the tail before growth/trimming. Valid null operations are checked in the parent. The shared `expect_abort.h` helper checks both the signal and the scenario-specific diagnostic so a setup assertion cannot masquerade as successful protection.

**`allocation_guard.c` — `build/allocation_guard`.** Why: requested-size canaries detect overwrites that may not reach the next block header. Allocate 13 bytes and flip byte 13, then call free, realloc or size in separate children. Another child corrupts the stored requested size to SIZE_MAX. Expect SIGABRT and the allocation-guard diagnostic. The nonfatal cases check allocations of sizes 1–128, exact requested size in debug, realloc 20→10→24→1024 with preservation and failed SIZE_MAX request, calloc(13,3), overflow rejection and diagnostic corruption/restoration. This is diagnostic coverage, not proof of detection of every overflow.

**`free_poison.c` — `build/free_poison`.** Why: a write to freed payload can damage future allocations even when the header is intact. With three 64-byte allocations, corrupt the protected byte immediately after the free-list links in a freed middle block, then trigger reuse or coalescing. Corrupt the free tail and trigger growth or trimming. Each child should abort. Normal-path tests verify detection by `validateHeap`, restoration, reuse, growth, trimming and live guard contents. Boundary tests allocate sizes 1, 16, 240, 256, 272, 512, 528 and 2048; with a live guard, free the first block and flip/restore each applicable protected byte at offsets relative to the links of 0, 1, 255, 256, 257, 511, 512 and the final payload byte. Each change must fail the poison check and each restoration must pass. The shared abort helper requires the freed-memory corruption diagnostic, preventing a child setup assertion from being counted as successful detection.

## 3. Realloc scenarios

**`verification/realloc_scenarios.c` — `build/realloc_scenarios` and `build/realloc_scenarios_debug`.** Why: deterministic cases guarantee that specific resizing branches are executed, rather than hoping a randomized sequence happens to exercise them. Each test independently cleans up and checks the original break and heap validity. The debug build also checks canaries and poisoning. `make verify` runs both.

| Function | Reproducible scenario | Expected result |
| --- | --- | --- |
| `testInPlaceGrowth` | Allocate 128, 512 and 64 bytes; free the 512-byte neighbor; grow the first to 400; request 64 more bytes. | Pointer unchanged, break unchanged, first 128 bytes and guard preserved. The proposed stronger check requires reuse of the exact split remainder with no extra growth. |
| `testCompleteNeighborAbsorption` | Allocate 128, 256 and 64 bytes. Free the middle and request combined user capacity including the recovered header. | Same pointer, absorbed bitmap entry removed, old data preserved. |
| `testFallbackGrowth` | Allocate three 64-byte blocks; free the middle; grow first to 8192. | Different pointer because neighbor cannot satisfy request; existing data and guard intact. |
| `testFailedGrowth` | Allocate and fill 128 bytes; request SIZE_MAX. | NULL, same break, size, bitmap count and original data. |
| `testShrinkAndReuse` | Allocate 1024 and a 64-byte guard; shrink first to 128; request 256. | Same pointer, smaller physical capacity, exact remainder reused without growth, live data intact. |
| `testShrinkWithFreeNeighbor` | Allocate 1024, 512 and a 64-byte guard; free middle; shrink first to 128. | Single combined free remainder; correct combined size and physical successor. |
| `testSmallRemainder` | Shrink 64 bytes to 63. | Same block capacity and bitmap count: no invalid tiny free block. |
| `testTailReclamation` | Allocate 32768 and shrink to 128. | Pointer unchanged; real break decreases; retained data preserved. |
| `testDirectTailExpansion` | Allocate exactly one chunk minus header and optional guard overhead; grow by 8192. | Pointer unchanged, break increases, original bytes preserved. |
| `testTrailingFreeNeighbor` | Allocate 128 with a free tail; grow to three chunks. | Same pointer, free tail extends and is absorbed, data intact. |
| `testRejectedTailExpansion` | Allocate a chunk-filling block; externally increase break by one chunk; request growth; restore external break. | Growth rejected without altering the original data, size or bitmap count. Normal cleanup succeeds. |

## 4. Libc interface compatibility

**`verification/libc_compatibility.c` — `build/libc_compatibility`.** Why: replacing malloc requires more than allocation success. Confirm symbol origin via `dlsym`/`dladdr`; exercise zero-size allocations, 128-byte alignment/data, calloc(32,16) after freeing a 512-byte allocation filled with 0xAB while a 64-byte guard remains live (require the same address, all 512 bytes zero and unchanged guard), overflowing malloc/calloc/realloc, realloc(NULL,64), growth to 4096, shrink to 32, realloc(ptr,0) and errno preservation for free and free(NULL). Expected: semantics of the targeted glibc interface, including ENOMEM and surviving original allocations.

**`verification/aligned_allocation.c` — `build/aligned_allocation`.** Test posix_memalign origin, ten alignments (8–8192) and six sizes (1, 13, 64, 127, 1024, 4097), checking 60 combinations and normal free compatibility. Reject alignments 24 and 0 and oversized request without changing caller output pointer or errno. Reallocate a 4096-aligned 128-byte object to 8192 and preserve data; test zero-size aligned request. Why: aligned allocation was needed for Rust sort compatibility, and these cases verify its independent contract.

**`verification/extended_libc.c` — `build/extended_libc`.** Confirm origin of all 12 replacement symbols, aligned_alloc/memalign at powers of two, page-aligned valloc/pvalloc and rounding, usable-size queries for sizes 1–256 plus NULL, native reallocarray growth and multiplication-overflow handling, invalid alignment and oversized requests, and sized frees preserving errno. Why: libraries may call these interfaces without explicitly calling malloc. Nonmultiple aligned_alloc requests are tested as a target-glibc compatibility behavior, not a portable ISO C promise.

Run all three via `make verify-libc`; it supplies the appropriate LD_PRELOAD library and tests both profiles. Each suite's local interposition check makes standalone execution fail rather than silently testing the native allocator.

## 5. System-call failure injection

**`verification/system_call_failures.c` — `build/system_call_failures_release`, `build/system_call_failures_debug`.** Linker wrapping injects ENOMEM from positive/negative sbrk and MAP_FAILED from mmap. Why: real kernel resource exhaustion is not reliably reproducible and cannot be safely required for a routine test.

| Function | Fault and expected result |
| --- | --- |
| `testInitialMmapFailure` | Reject initial 128-byte allocation; heap and bitmap remain empty; retry works. |
| `testInitialSbrkFailure` | Reject positive sbrk after initial bitmap reservation; mapping released, break unchanged; retry works. |
| `testBitmapExpansionFailure` | Keep 128-byte live block, fail mmap during a 1 MiB request; preserve break, bitmap capacity/count and data, then retry. |
| `testAllocationGrowthFailure` | Keep a 128-byte block, fail growth for 16384 bytes; preserve existing block and state, retry succeeds. |
| `testReallocGrowthFailure(true/false)` | Fail positive growth for a direct tail or an allocated block followed by a free tail; realloc to 16384 returns NULL, preserves data/size/break/count, retry grows in place. |
| `testCompleteTrimFailure` | Fail negative sbrk during free of 16384 bytes; retain valid free memory, reuse it and then release normally. |
| `testTrailingTrimFailure(true/false)` | Keep an allocated anchor and fail exact or partial tail trimming; preserve anchor and break; reuse free space, retry trimming and clean up. |

| `testBitmapReplacementFailure` | Keep a 128-byte live allocation, fail the first munmap when reserving a larger bitmap for a 1 MiB allocation. Check that the replacement mapping is released, the original bitmap and break are preserved, and retry and complete release succeed. |
| `runBitmapCleanupFailure(0)` | Fail initial positive sbrk and the following bitmap cleanup munmap. In a child process, require SIGABRT and the exact block-index diagnostic. |
| `runBitmapCleanupFailure(1)` | Allocate 128 bytes, then fail bitmap release after complete heap trimming. Require the same fatal diagnostic and signal in a child process. |

The original nine scenarios passed with eleven injected failures per profile. The extended suite expects twelve parent-process injections plus two isolated child scenarios (three additional injected failures in the children). The parent counter does not include child injections. Simultaneous failure of both munmap calls during bitmap replacement is not tested; the current implementation ignores failure to discard the replacement mapping, so that exceptional path can leak a mapping.

## 6. Stress, concurrency and sanitizers

**`verification/thread_safety.c` — `build/thread_safety`, `build/thread_safety_debug`.** Eight workers, 32 blocks each, 100 rounds; alternating custom/libc allocation; grow each by 128 bytes; allocate and check calloc(16,16); transfer ownership via barrier; free neighbor's blocks using the opposite API from original allocation. Why retain it: allocations, realloc and calloc/free of different workers can interleave in the first phase; this mixed schedule and guaranteed cross-API free are not identical to the extended phased workload.

**`verification/concurrent_stress.c` — `make verify-concurrent`.** Eight workers × 32 blocks × 200 rounds. Deterministic per-thread requests select malloc, HmmAlloc, calloc or aligned allocation; resize a neighbor's blocks (including oversized failures); free them. Main thread validates all live data, non-overlap and heap twice per round while workers wait at barriers. Expect 51,200 primary allocations, reallocations and deallocations each per profile, 400 inspection points and empty test-owned slots at end. The runtime may legitimately retain allocations. `make verify-tsan` exercises the same source with custom APIs only, without libc replacement wrappers; it is evidence against instrumented races, not a guarantee for all thread schedules.

**`verification/randomized_stress.c` — `make verify-stress`.** Five fixed seeds (12345, 67890, 314159, 271828, 987654321), 128 slots, 50,000 iterations per seed; sizes 1–16,384, alignments 16–4096. Randomly allocate, calloc, align, free, resize, attempt SIZE_MAX realloc or query size. Check old data, zeroing, alignment, non-overlap, periodic full integrity and final break/bitmap restoration. Expect 250,000 iterations per profile. Test-check failures report the seed, zero-based operation, slot, phase, source line and failed expression; rerunning the fixed seed reproduces the deterministic operation sequence. Allocator-internal aborts are not intercepted by this diagnostic. `make verify-ubsan` repeats the workload with instrumentation and fails on reported undefined behavior. Neither sanitizer establishes the absence of all errors.

## 7. Application compatibility

**`verification/application_compatibility.py` — `make verify-applications`.** Construct isolated fixtures and a temporary Git repository. Execute native glibc and both preloaded profiles, compare exit code, stdout and stderr byte-for-byte. Cases: true, ls, text sort, numeric sort of 20,000 numbers, matching and nonmatching grep (exit 1 is expected), sed, awk, find, gzip compression/decompression, tar creation/member read, Python default allocation and PYTHONMALLOC=malloc with 10,000 objects, git status/log/diff. The original debug Python timeout led to chunk-based poison verification; the subsequent recorded run passed 18/18 per profile. Why: real applications exercise allocation sequences not explicitly anticipated by unit tests. Results are specific to the tested executables and environment.

## 8. Benchmarks are evidence, not additional correctness requirements

- `memory_benchmark.c`: compare requested bytes with acquired heap bytes for small and larger batches; quantify metadata efficiency.
- `performance_benchmark.c`: measure allocation/free/fragmented workload performance of the current implementation; useful historically for indexed validation, not a universal speed guarantee.
- `fragmentation_benchmark.c`: deliberately change free-list ordering, request 480 then 4000 bytes; illustrates First Fit's sensitivity to ordering.
- `fit_strategy_benchmark.c`: deterministic workloads compare First Fit, Best Fit and bounded Best Fit using experimental source variants. Retained First Fit due to lower measured allocation latency despite higher fragmentation.
- `realloc_benchmark.c`: adjacent growth, tail growth and tail shrink; measure latency, pointer preservation and program-break changes against the baseline.
- `benchmarks/libc_comparison.c` and `benchmarks/compare_libc.py`: one executable, native vs preloaded release, three workload distributions × five runs; compare latencies and workload time. Process RSS is not allocator-only footprint. All 30 recorded runs passed.

These are relevant historical experiments. Keep them separate from pass/fail qualification; organize benchmark source files and reproduction commands consistently after checking references in existing result reports. Preserve raw data; do not regenerate or replace historic measurements merely to normalize formatting.

## Remaining test-quality work

- Preserve the distinction between smoke, focused, stress, sanitizer, compatibility and performance tests. Do not delete a test simply because a different suite exercises the same API.
