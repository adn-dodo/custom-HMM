# Heap protection and failure policy

HMM uses structural checks in both profiles and optional debug diagnostics. Its aim is to catch a defined set of allocator misuse and consistency failures before continuing with unsafe metadata. It is not a general memory-safety system or a hardened security boundary.

## 1. Independent ownership and physical validation

Before operating on a non-null user pointer, `requireAllocatedBlock` calls `findIndexedBlockByPayload`. The latter checks alignment, managed boundaries and the actual break before converting the candidate payload to a header address. The index establishes registered membership and allocation state before the candidate header is read. Layout checks reject invalid size, reserved flags or out-of-range extent. The immediate predecessor must end at the current header, the successor must point back, and the last block must match the tracked tail. The header state and index state must agree. Finally, a pointer to a valid free block is rejected as already freed.

This catches foreign, misaligned and interior pointers, absorbed block headers and many metadata inconsistencies. It cannot tell whether a stale pointer refers to a new live object at the same address. Independent physical traversal is retained to compare indexed lookup in tests. Full `validateHeap` additionally checks the entire physical chain, absence of adjacent free blocks, index counts, list membership and enabled diagnostics; it is not run after every public call.

## 2. Free-list integrity

Before following free-list links, `requireFreeLinks` verifies that the target is a registered, structurally valid free block. `validateLinkedBlock` checks head consistency, rejects self-links and checks reciprocal neighbor links. `findFirstFit` additionally verifies traversal order by comparing the current previous pointer with the previous visited entry. Removal checks the free payload poison when enabled, then updates the validated neighbors. These checks defend against many corrupted-link cases, not arbitrary coordinated corruption of all metadata.

## 3. Debug allocation canaries

`allocationGuard.c` computes a deterministic 64-bit value from a fixed constant, header address and request size. It stores that value immediately after the requested bytes and stores the requested size at the end of the physical payload. During free, realloc and size queries, the request field must be in range and the canary must match. On successful resize the guard is rewritten at the new request boundary. `validateHeap` also checks live allocation guards when enabled.

Example: allocate 20 bytes; an out-of-bounds write at byte index 20 can change the first canary byte. The next checked free, realloc or size query detects the mismatch and aborts. It does not trap the write when it occurs. The canary is not a secret; an overwrite may skip it, restore it or corrupt multiple fields coherently. Reads beyond a boundary are not detected by this mechanism. Header protection and canary checks address different classes of error.

## 4. Debug freed-memory poisoning

`freePoison.c` initializes the region after `FreeLinks` to `0xDD` upon insertion into the free list. New bytes of an extended free tail are also poisoned. Before reuse or unlinking, and before trailing growth or trimming where applicable, the protected bytes are checked. Full heap validation checks them too. The optimized verification compares 256-byte chunks against a stack buffer, with a final partial comparison. It retains the same protected region as the former byte-by-byte scan.

Example: allocate two blocks, free the first while the second keeps the first within the arena, then alter a byte in its poison region. A later checked reuse of the block must terminate with the freed-memory diagnostic. Such deliberate invalid writes belong only in isolated negative tests, never in normal application code. Link bytes are not poisoned because they are active metadata, so very small free payloads may have no poison region. The mechanism cannot detect reads, writes that leave the poison unchanged, or every access after reuse or unmapping.

## 5. Failure policy

| Condition | Behavior |
|---|---|
| Zero request or arithmetic overflow in custom allocation | Return `NULL` without forming an undersized block |
| Libc allocation failure | Return null with `ENOMEM` as appropriate; alignment adapters follow their own return conventions |
| Invalid live-pointer operation or inconsistent physical/index state | Diagnostic and `abort()` for the checked public operation |
| Free-list corruption or guard/poison mismatch | Diagnostic and `abort()` |
| Allocation cannot reserve index storage or grow the break | Return allocation failure; preserve prior live allocations |
| Index replacement cannot unmap the old mapping | Keep old index, attempt to unmap the candidate mapping and fail allocation |
| Initial positive break growth fails | Release newly reserved index if possible; return failure, or abort if index cleanup fails |
| Negative break movement fails | Retain the free region; restore temporarily removed list/index entries when needed |
| Complete arena trimming succeeds but index release fails | Abort rather than continue with inconsistent state |
| Actual break differs from tracked break | Refuse growth/trim at the ownership checks; invalid structures may cause an earlier diagnostic |
| Mutex lock/unlock fails | Diagnostic and `abort()` |

`reportHeapError` uses `write` to standard error and then `abort`, avoiding formatted I/O in the corrupted-heap path. A write failure does not prevent termination. Negative tests check the specific diagnostic and `SIGABRT` rather than treating any crash as success. Low-level diagnostic lookup and `validateHeap` can return failure instead of aborting; the caller determines the policy.

There is a known corner case: if both unmapping the old index and cleanup of its proposed replacement fail, the cleanup return value is ignored and the replacement mapping may leak. This simultaneous failure was not qualified. The injected failure tests verify intended recovery and fatal paths individually; they are not tests of actual kernel resource exhaustion.

## 6. Evidence and configuration

| Check | Release | Debug | Relevant verification |
|---|---|---|---|
| Boundary, membership, state and physical links | Yes | Yes | `indexed_lookup`, `allocation_state`, `heap_integrity` |
| List consistency | Yes | Yes | `protection_failures` |
| Canary | No | Yes | `allocation_guard` |
| Poison | No | Yes | `free_poison` |
| Failure handling | Yes | Yes | `system_call_failures_release`, `system_call_failures_debug` |
| Mutex | Yes | Yes | `thread_safety`, `concurrent_stress`, core-only TSan |

The test guide lists exact scenarios and reproduction commands. The debug profile adds detection and cost; it does not make invalid access safe. See [limitations](LIMITATIONS.md) for the scope of the claims.
