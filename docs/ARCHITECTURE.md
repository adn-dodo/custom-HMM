# Architecture

This guide describes the simplified implementation following the test-suite consolidation. For the reasons behind the architecture, see [design decisions](DESIGN_DECISIONS.md). For byte-level representations, see [memory layout](MEMORY_LAYOUT.md).

## 1. Module boundaries

```mermaid
flowchart TD
    User[Application] --> API[inc/Hmm.h / allocatorApi.c]
    User --> Libc[heapWrappers.c]
    Libc --> API
    API --> Alloc[HmmAlloc.c]
    API --> Free[HmmFree.c]
    Alloc --> Free
    Alloc --> List[freeList.c]
    Free --> List
    Alloc --> Heap[heap.c]
    Free --> Heap
    Heap --> List
    Alloc --> Guard[allocationGuard.c]
    Free --> Guard
    List --> Poison[freePoison.c]
    Heap --> Poison
    Alloc --> Protect[protection.c]
    Free --> Protect
    List --> Protect
    Heap --> Protect
    Protect --> Index[blockIndex.c]
    Heap --> Index
    Heap --> Break["sbrk(): allocation arena"]
    Index --> Map["mmap()/munmap(): independent index"]
```

Arrows represent selected runtime dependencies, not header includes or a strict acyclic dependency graph. Diagnostic helpers are also used by other modules. All production modules share the internal representations in `hmmInternal.h`.

| Module | Responsibility | Important functions |
|---|---|---|
| `inc/Hmm.h` | Public custom API | `HmmAlloc`, `HmmFree`, `hmmCalloc`, `hmmReAlloc`, `hmmSize` |
| `allocatorApi.c` | Own mutex and public locking boundary | `lockHeap`, `unlockHeap`, `allocateAligned` |
| `HmmAlloc.c` | Request normalization, selection, splitting, aligned allocation and resize | `requiredPayloadSize`, `canSplitBlock`, `splitBlock`, `findOrGrowFreeBlock`, `finishAllocation`, `allocUnlocked`, `alignedAllocUnlocked`, `callocUnlocked`, `reallocUnlocked` |
| `HmmFree.c` | Free and physical merging | `freeUnlocked`, `mergePhysicalBlocks` |
| `freeList.c` | LIFO insertion, removal and First Fit | `insertFreeBlockAtFront`, `removeFreeBlock`, `findFirstFit`, `validateLinkedBlock` |
| `heap.c` | Arena state, positive/negative break changes | `increaseProgramBreak`, `roundHeapGrowth`, `growHeap`, `extendAllocatedTail`, `trimHeap` |
| `protection.c` | Safe pointer lookup, structural consistency, error reporting | `findIndexedBlockByPayload`, `requireAllocatedBlock`, `validateHeap`, `trackPhysicalBlock`, `untrackPhysicalBlock` |
| `blockIndex.c` | External two-bit index, capacity and mapping lifetime | `reserveBlockIndex`, `registerBlockOffset`, `unregisterBlockOffset`, `getBlockIndexAllocationState`, `releaseBlockIndex` |
| `allocationGuard.c` | Debug allocation boundary diagnostics | `getGuardedAllocationSize`, `writeAllocationGuard`, `getCheckedUserSize` |
| `freePoison.c` | Debug free payload initialization/checking | `poisonFreePayloadFrom`, `hasValidFreePoison`, `checkFreePayload` |
| `heapWrappers.c` | GNU libc adapter | Allocation-family symbols and alignment/error handling |
| `hmmInternal.h` | Private data types, constants and common helpers | `block`, `FreeLinks`, `HeapState`, accessors |

The simplification refactor centralizes size normalization, splitting eligibility, allocation finalization and chunk rounding. It retains separate reference traversal for test comparison rather than making every validator depend on the index. Internal interfaces are hidden from the shared-library export surface using the visibility attribute.

## 2. State and invariants

`HeapState` contains the raw initial program break, tracked end of managed storage, head of the free list and last physical block. The index keeps a separate mapped byte array, capacity and registered-block count. A single mutex is owned by `allocatorApi.c`.

At stable boundaries between allocator operations, the following should hold:

1. An empty arena has null heap state and no index mapping or entries. A live arena starts after optional alignment padding and ends at `programBreak`; the actual break must not lie below that managed end.
2. Blocks form a contiguous physical chain with aligned headers and payload sizes, valid minimum payloads and no unknown flag bits. The first previous pointer is null; every subsequent previous pointer identifies its immediate physical predecessor. The final block ends exactly at the tracked break.
3. Every physical header has one registered bitmap entry with matching allocated/free state. The registered count matches the physical block count.
4. Every free block appears once in the free list; allocated blocks do not appear there. Free-list neighbor links are reciprocal and the head has a null previous link. The list order is independent of address order.
5. No two adjacent physical blocks remain free after a completed operation. Splitting, merging and trimming maintain physical links, bitmap entries and the tail pointer together.
6. If enabled, allocated blocks have valid guards and the non-link portion of each free payload has the expected poison bytes.

Temporary transitions (such as a detached block during splitting) need not satisfy every stable-state invariant until the operation finishes. `validateHeap()` is a diagnostic checker, not a public synchronized API. Invoke it only under exclusive access or when all allocator activity is quiescent.

## 3. Operation paths

### Allocation

The public API locks once and calls `allocUnlocked`. `requiredPayloadSize` converts a nonzero request to aligned physical capacity, including guards when enabled and the minimum free-link payload. `findOrGrowFreeBlock` first searches the list, then obtains storage through `growHeap` if necessary. The selected free block is removed, `finishAllocation` splits a valid remainder, updates allocation state and writes the optional guard. Failure to acquire a block returns `NULL`.

For higher alignment, `alignedAllocUnlocked` searches conservatively for a block large enough to accommodate alignment adjustment. It splits a leading free block when needed, ensuring it can hold its own header and free links, then follows the same finalization path. No separate hidden offset word is placed immediately before the returned pointer: it is the ordinary payload of a real registered block.

### Deallocation

`freeUnlocked` validates the pointer and its guard before changing state. It marks the block free, detaches and merges a free successor, then detaches and merges a free predecessor. The merged block is inserted at the list head and `trimHeap` considers returning trailing storage. `mergePhysicalBlocks` removes the absorbed block's index entry, adds its header and payload to the surviving block, and repairs the successor's previous pointer or the tail. The physical and free-list operations are deliberately separate.

### Reallocation

`reallocUnlocked` handles null and zero cases first, then validates the existing allocation. If the new request fits its capacity, shrinking preserves its pointer; a sufficiently large remainder is split after absorbing an already-free successor, and trimming may reclaim the tail. Otherwise `tryExpandInPlace` considers the immediate free successor, extending it if it is the tail and insufficient, or directly extending an allocated tail. It never moves live neighboring allocations. When in-place growth fails, it allocates new storage, copies preserved bytes and frees the old block only after success. Release tracks physical capacity rather than the original request; debug tracks the requested length.

### Operating-system boundary

Before positive growth, `increaseProgramBreak` checks the current break against the tracked break when an arena exists and reserves bitmap capacity before moving the break. New storage grows in 4096-byte chunks, plus initial padding when needed. If an existing free tail can serve the request by extending, no extra block header is needed. Negative growth releases only a trailing free region. Full arena release restores the initial raw break; partial release uses the 8192-byte threshold and retains a valid remainder or removes the tail entry. Failed break changes preserve the existing arena, with list/index rollback where necessary. See [failure policies](HEAP_PROTECTION.md#failure-policy).

## 4. Internal contracts

| Operation | Preconditions | Effects / result |
|---|---|---|
| `allocUnlocked`, `alignedAllocUnlocked`, `freeUnlocked`, `reallocUnlocked`, `callocUnlocked`, `sizeUnlocked` | Exclusive allocator access; public pointer rules still apply | No additional mutex acquisition; complete operation or reported failure |
| `splitBlock(current, size)` | Valid block, aligned size; free block detached or current allocated; safe physical chain | If representable, creates tracked free remainder and repairs physical links |
| `finishAllocation` | Valid sufficiently large free block already detached | Splits as needed, marks allocated, writes guard, returns payload |
| `mergePhysicalBlocks(left, right)` | Valid adjacent blocks; right is detached, free and tracked; left not linked as an independent free-list entry | Removes right index entry; left absorbs header and payload; updates successor/tail |
| `insertFreeBlockAtFront` | Valid free block not already in list; consistent physical/index state | Inserts and initializes poison region |
| `removeFreeBlock` | Valid listed free block | Validates links and poison, unlinks, clears old links |
| `trackPhysicalBlock` / `untrackPhysicalBlock` | Valid block offset; corresponding registration absent/present respectively | Updates independent membership and state or aborts |
| `findIndexedBlockByPayload` | May receive an untrusted pointer; exclusive or quiescent access | Returns validated block or `NULL`, without accepting an arbitrary interior address |
| `validateHeap` | Exclusive or quiescent access, not concurrent with mutation | Diagnostic boolean; physical traversal, bitmap counts, free-list checks and optional guards/poison |

Low-level helpers such as `payloadToBlock` and `getNextPhysicalBlock` are arithmetic helpers for already valid metadata, not untrusted-pointer validators.

## 5. Public interface and libc adapter

Custom API semantics are documented in the [README](../README.md). The wrappers implement Linux/glibc-oriented behavior separately: successful zero-size allocation requests map to a one-byte request; multiplication and oversized requests are rejected; failures set `ENOMEM` where applicable. `realloc(p, 0)` frees a non-null allocation and returns null, following the targeted glibc behavior (not a portable C23 contract). `free` delegates to `HmmFree`, which preserves `errno`.

`posix_memalign` requires a power of two that is a multiple of pointer size, returns an error number, leaves the output pointer unchanged on failure, and preserves `errno`. `aligned_alloc` and `memalign` validate power-of-two alignment; this implementation accepts sizes not divisible by alignment, matching the tested glibc-oriented behavior rather than enforcing every historical C standard constraint. `valloc` and `pvalloc` query page size, with the latter rounding safely to a page multiple. `malloc_usable_size` reports capacity in release and requested length in debug; do not rely on spare capacity beyond the originally requested size. Sized deallocation wrappers ignore the size/alignment hints and validate via the ordinary free path. Native glibc `reallocarray` was tested through interposition.

## 6. Synchronization and complexity

The mutex protects heap state, physical links, list links, index and guard updates during public operations. Public wrappers do not invoke another locking public API from inside the critical section; internal calls use unlocked operations. The mutex does not protect arbitrary caller accesses to allocated data; ownership transfer and object lifetime still require application synchronization. No async-signal-safety or multithreaded fork-safety claim is made.

Indexed lookup checks a bounded set of neighboring headers, rather than walking all physical blocks. First Fit is O(F) in the number of free blocks; link updates, split and local merge are constant-size metadata changes apart from validation, optional poison scans, index resizing and OS operations. Full heap validation walks the physical chain and uses a reference walk for each free-list entry (worst case O(B × F), with B physical blocks). Realloc copying and calloc zeroing depend on byte count. Index expansion copies the old bitmap; poisoning and verification are linear in the relevant payload size. These bounds describe algorithmic work, not wall-clock latency.
