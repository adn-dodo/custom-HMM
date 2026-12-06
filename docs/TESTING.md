# Testing and validation report

This report records validation performed during development. The minimal submission keeps the annotated regression source in `test/main.c`; the complete executable extended suite, with comments explaining each scenario, is preserved at the Git tag `hmm-v2-full-validation`. A recorded PASS is historical evidence, not a promise that every future execution will pass.

Archived source commit: `ef575c94c4908dc7e7956059c8a9faa5407e053b`.

## Run the retained regression tests

```sh
make clean
make
make test
make release
make debug
make BUILD_DIR=build/debug CPPFLAGS="-Iinc -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1" CFLAGS="-Wall -Wextra -g3 -fPIC -O0" test
```

| Test | Scenario and expected result | Recorded outcome |
|---|---|---|
| Heap trimming | Allocate/free batches of 1024 small, 100 large and two roughly 50 KiB blocks; final break must equal initial break. | PASS |
| Data integrity | Fill 100 live 100-byte arrays with patterns derived from block and word indices; read before freeing; every word must match. | PASS |
| Small allocations | Exercise small requests, verifying successful allocations and usable storage. | PASS |
| Realloc | Resize a populated allocation; retained bytes must be unchanged. | PASS |
| Calloc | Allocate zero-initialized storage; all requested bytes must be zero. | PASS |

These are quick smoke/regression checks, not substitutes for the extended cases below. Source comments describe the actual retained scenarios.

## Reproduce extended verification

```sh
git fetch origin tag hmm-v2-full-validation
git worktree add --detach ../custom-HMM-full-validation hmm-v2-full-validation
cd ../custom-HMM-full-validation
make clean && make && make test && make verify && make verify-libc && \
make verify-stress && make verify-ubsan && make verify-concurrent && \
make verify-tsan && make verify-applications
```

Use Linux, GCC, GNU Make and GNU coreutils; extended application comparisons require Python and the tested command-line applications. Sanitizer runs require a compatible compiler/runtime. Both release and debug configurations are exercised where the original targets specify them. The tests are removed from the minimal submission branch only; those Makefile targets are available at the archived revision.

## Focused verification (`make verify`)

| Source in archived tree | Why and how | Expected result / historical outcome |
|---|---|---|
| `break_patterns.c` | Exercise three allocation/free patterns with real `sbrk(0)` measurements and checks of surviving data. | First two patterns retained 106496 B before/after; third reduced 106496 to 53248 B; all passed, including live data. |
| `compact_metadata.c` | Allocate 1000 tiny blocks, check alignment and data, then free neighbors in both directions and reuse the merged block. | No corruption, correct coalescing and complete release; PASS. |
| `heap_integrity.c` | Validate empty and populated heaps; deliberately corrupt sizes, physical links, free-list membership/cycles, tail and reserved flags. | Diagnostic validator rejects invalid states and accepts restored/empty states; PASS. |
| `block_index.c` | Register/unregister aligned offsets, test interior/out-of-range and duplicate entries, grow and release mapping. | Correct membership/state and retained entries after expansion; PASS. |
| `block_index_lifecycle.c` | Check index during splitting, coalescing, full/partial trimming, expansion and initial break alignment; inject missing/unexpected entries. | Index follows physical topology and detects discrepancies; original break restored; PASS. |
| `indexed_lookup.c` | Compare index lookup against independent physical traversal; test foreign, interior, absorbed, free and released pointers and corrupted neighbors. | Correct pointer identification and rejection of corrupt layouts; PASS. |
| `allocation_state.c` | Deliberately mismatch header flags and index state, then test ordinary reuse. | Independent state inconsistency detected; ordinary state transitions match; PASS. |
| `protection_failures.c` | In child processes, call free/realloc/size on invalid pointers or use corrupted free-list links/tail metadata. | Exact HMM diagnostic and SIGABRT required, not an unrelated assertion failure; valid NULL operations succeed; PASS. |
| `allocation_guard.c` | Corrupt one byte past the request or stored size; trigger free, realloc and size query; also exercise ordinary guarded allocations. | Expected abort for corruption; valid operations preserve data; PASS. |
| `free_poison.c` | Modify freed bytes before reuse, merge, growth or trimming; exercise chunk boundaries in poison checks. | Expected diagnostic abort; normal reuse and cleanup succeed; PASS. |
| `thread_safety.c` | Eight threads, 32 slots, 100 rounds; mixed allocations, realloc, calloc and cross-thread free. | 25,600 primary allocations per profile; valid data and final heap; PASS in both. |

### Realloc scenarios

`realloc_scenarios.c` combines the original three test files. Each scenario has its own source-level notes; pointer identity, data, break and structural assertions determine the outcome. All 11 passed in both profiles.

| Scenario | Logic and expected result |
|---|---|
| In-place growth | Free a successor between a live block and a guard; expand into it and allocate the split remainder. Pointer/data preserved, exact remainder reused, break unchanged. |
| Complete neighbor absorption | Grow to consume the available neighbor with no valid remainder. Absorbed bitmap entry disappears. |
| Fallback growth | Prevent sufficient adjacent expansion and resize. Allocation moves, retained bytes survive. |
| Failed growth | Request `SIZE_MAX` for a live allocation. NULL returned, original data and heap state preserved. |
| Shrink and reuse | Reduce a large live allocation and allocate from its remainder. Pointer retained and released space reusable. |
| Shrink with free neighbor | Shrink next to an already free successor. Resulting free space is coalesced. |
| Small remainder | Shrink by too little to form a valid block. No invalid tiny remainder is created. |
| Tail reclamation | Shrink a large trailing block. Negative `sbrk()` reclaims space without losing retained bytes. |
| Direct tail expansion | Resize an allocation at the break. Pointer unchanged and break grows. |
| Trailing free neighbor | Expand through an insufficient but extendable free tail. Pointer/data preserved. |
| Rejected tail expansion | Modify the external break and attempt growth. Growth rejected; old allocation intact. |

### Failure injection

`system_call_failures.c` wraps `sbrk`, `mmap` and `munmap` using GNU linker `--wrap` rather than exhausting the real machine. The scenarios distinguish recoverable failures from the expected fail-fast policy.

| Scenario | Expected behavior |
|---|---|
| Initial mmap / initial sbrk failures | Return failure and preserve empty state; subsequent allocation succeeds. |
| Bitmap expansion / allocation growth failures | Return failure; existing data and metadata remain valid. |
| Direct-tail / free-neighbor realloc failures | Preserve the original allocation and permit retry. |
| Complete / exact trailing / partial trim failures | Preserve or restore free-list and bitmap state so allocation and trimming remain possible. |
| Bitmap replacement munmap failure | Retain original index, release replacement and report allocation failure. |
| Initial growth rollback / final trim munmap failures | Exact index-error diagnostic and SIGABRT in isolated child processes. |

All 12 named scenarios passed per profile after extending munmap coverage; the test reported 12 injected failures in the parent process, with fatal cases tested separately in children. Simultaneous failure of both mapping cleanup calls is not guaranteed recoverable. Recovery, data integrity and complete heap release checks passed for the recoverable cases.

## Libc and applications

`make verify-libc` runs standalone executables against each library using LD_PRELOAD. `libc_compatibility.c` verifies interposition, zero size, data/alignment, ENOMEM, failed realloc, free errno and zeroing a dirty 512-byte reused block guarded against trimming. `aligned_allocation.c` tests 60 size/alignment combinations per profile plus invalid alignment, zero-size, error behavior and aligned realloc/free. `extended_libc.c` verifies 12 interposed allocation symbols, native reallocarray compatibility, page alignment and sized free. Both profiles passed.

`make verify-applications` compares native and preloaded exit status, stdout and stderr for 18 cases: true, ls, text/numeric sort, matching/nonmatching grep, sed, awk, find, gzip compression/decompression, tar creation/read, default Python/PYTHONMALLOC=malloc, and git status/log/diff. The post-simplification application run reported 18/18 release and 18/18 debug (36 comparisons). This does not establish compatibility with every application or libc version.

## Stress and sanitizer results

| Target | Scenario | Recorded result |
|---|---|---|
| `verify-stress` | 128 slots; 50,000 randomized operations per seed, seeds 12345, 67890, 314159, 271828, 987654321. Allocation, free, realloc, calloc, aligned requests and failed realloc; check patterns, nonoverlap, heap/index and final release. | 250,000 iterations per profile, both PASS. |
| `verify-ubsan` | Same core-only randomized workload with undefined-behavior sanitizer, stopping at first report. | 250,000 iterations per profile, both PASS; no reported UB. |
| `verify-concurrent` | Eight threads, 32 slots, 200 rounds; synchronized allocate, resize and cross-thread free, checking all live ranges/data and heap at inspection points. | 51,200 primary operations of each kind per profile, both PASS. |
| `verify-tsan` | Core-only concurrent workload instrumented with ThreadSanitizer (without libc wrapper interposition). | Both profiles passed with no reported data race. |

The updated randomized suite reports seed, operation and slot on test-check failure. Expected aborts require exact diagnostics, not merely a signal. Stress and sanitizer success applies to the instrumented executions; it cannot establish that every possible workload is defect-free.

## Benchmark evidence

The archived `benchmarks/` directory contains the memory and operation-timing programs, controlled fragmentation experiment, strategy comparison, realloc experiment, poison-optimization records and glibc comparison. Their purpose, quantitative results and limitations are summarized in the [README](../README.md#historical-measurements). The archive also retains raw CSVs and experimental patches for reproduction. Measurements are historical, not a new measurement of the compact submission. The environment record for the glibc comparison was captured after the original experiment.

## Final qualification scope

The full verification suite was exercised during development, including the test consolidation and the allocator simplification. The last user-reported application summary was 18/18 in each profile. The minimal tree changes packaging and documentation only, not production allocator behavior. Run `make test` in the minimal tree and the archived commands if a full independent qualification is required. No historical PASS is represented as a newly executed run.
