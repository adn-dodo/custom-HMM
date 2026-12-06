# Custom Heap Memory Manager (HMM)

A heap allocator implemented in C for Linux, developed from the original project skeleton. It uses real `sbrk()` calls to acquire and return allocation memory. The objective is to understand and implement the underlying mechanisms of a compact, maintainable allocator, with heap protection, synchronization and tested libc interoperability.

## Build and use

Requirements: Linux, GCC, GNU Make, pthreads and GNU coreutils (`timeout`).

```sh
make                 # build the static library and regression executable
make test            # run the five basic regression scenarios
make shared_lib      # build the default shared library
make release         # optimized libraries
make debug           # diagnostic libraries
make clean           # remove build artifacts
```

| Profile | Output directory | Protection |
|---|---|---|
| Default | `build/lib/` | Structural and bitmap checks |
| Release (`-O2`) | `build/release/lib/` | Structural and bitmap checks |
| Debug (`-O0 -g3`) | `build/debug/lib/` | Structural checks, canaries and free-memory poisoning |

The libraries are `libhmm.a` and `libhmm.so`. The default regression executable is `build/hmm_test`. Clean before changing flags for an existing build directory. To run the retained regression suite with debug protection, use `make BUILD_DIR=build/debug CPPFLAGS="-Iinc -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1" CFLAGS="-Wall -Wextra -g3 -fPIC -O0" test`.

### Use as a replacement allocator

```sh
make release
LD_PRELOAD="$PWD/build/release/lib/libhmm.so" /usr/bin/ls -la
printf '3\n1\n2\n' | LD_PRELOAD="$PWD/build/release/lib/libhmm.so" sort -n
```

Apply `LD_PRELOAD` to individual commands, not to the whole system. The shared library supplies `malloc`, `free`, `calloc`, `realloc`, `posix_memalign`, `aligned_alloc`, `memalign`, `valloc`, `pvalloc`, `malloc_usable_size`, `free_sized` and `free_aligned_sized`. Native glibc `reallocarray` interoperability was tested; HMM does not implement that symbol itself. The wrappers handle glibc-oriented zero-size semantics, overflow rejection, alignment and error reporting separately from the custom API. `free` preserves `errno`; `posix_memalign` returns an error code without modifying the output pointer on failure or changing `errno`.

### Custom API

Declared in [`inc/Hmm.h`](inc/Hmm.h):

| Function | Contract |
|---|---|
| `HmmAlloc(size)` | Aligned allocation; returns `NULL` for a zero request or failure. |
| `HmmFree(ptr)` | Release a live allocation, coalesce and consider trimming. `NULL` is a no-op. Preserves `errno`. |
| `hmmCalloc(nmemb, size)` | Check multiplication overflow, allocate and zero the requested bytes; zero total returns `NULL`. |
| `hmmReAlloc(ptr, size)` | Preserve existing data up to the smaller size. `NULL` behaves as allocation; a zero size frees a non-null pointer. Failed nonzero resizing preserves the old allocation. |
| `hmmSize(ptr)` | Returns usable payload capacity without canaries, or requested size with canaries; `NULL` returns zero. |

Non-null pointers to free, resize or query must refer to currently live allocations belonging to HMM. The custom API does not promise libc-specific `errno` semantics for allocation failures. Do not mix independent allocators that manipulate the program break.

## Architecture

```text
Application / libc API
        |
        v
heapWrappers.c (libc-specific semantics, when used)
        |
        v
allocatorApi.c (one global mutex)
        |
        v
HmmAlloc.c / HmmFree.c
   |        |         |
freeList.c  heap.c    protection.c
                         |
                      blockIndex.c
        allocationGuard.c / freePoison.c
```

| Source | Responsibility |
|---|---|
| `HmmAlloc.c` | Size normalization, selection, splitting, aligned allocation, calloc and realloc. |
| `HmmFree.c` | Deallocation and physical coalescing. |
| `heap.c` | Own and manage the program break; growth, trimming and rollback. |
| `freeList.c` | First Fit search, insertion, validated unlinking. |
| `protection.c` | Pointer, layout and neighbor validation; diagnostic heap checks. |
| `blockIndex.c` | Independently mapped membership and allocation-state bitmap. |
| `allocationGuard.c` / `freePoison.c` | Optional boundary guards and freed-memory corruption detection. |
| `allocatorApi.c` | Public synchronization and API delegation. |
| `heapWrappers.c` | Libc interface contracts and aligned allocation adapters. |
| `hmmInternal.h` | Internal metadata, helpers and declarations. |

Internal operations require exclusive heap access; public functions acquire the mutex once and call unlocked helpers. This avoids recursive locking when realloc or calloc uses allocation internally. The state consists of the initial and current tracked breaks, the free-list head and the last physical block.

## Block layout and metadata

On the tested x86-64 ABI (`sizeof(size_t) = sizeof(void *) = 8`, alignment 16):

```text
Allocated, release:
+----------------+-------------------+------------------------+
| sizeAndFlags 8 | previousPhysical 8| user payload / slack   |
+----------------+-------------------+------------------------+
|<---------- header: 16 B ---------->|                        |

Free:
+----------------+-------------------+-----------+-----------+---------+
| sizeAndFlags 8 | previousPhysical 8| prevFree 8| nextFree 8| unused  |
+----------------+-------------------+-----------+-----------+---------+
                                     |<---- freed payload ----------->|

Allocated, debug (after header):
+-----------------+----------+-----------------+------------------+
| requested bytes | canary 8 | alignment slack | requested size 8 |
+-----------------+----------+-----------------+------------------+
```

Payload sizes are aligned to `_Alignof(max_align_t)`. The low alignment bits can store flags without adding another header field. Bit 0 marks a free block; the other reserved bits must remain clear. The header records the previous physical block, and the next physical block is calculated from the current block's size. Physical adjacency is distinct from free-list order.

Free-list links occupy the first 16 bytes of the payload only while a block is free. When allocated, that space belongs to the user. A block must therefore have enough payload space for the links on subsequent free. The minimum release block is 32 bytes (16-byte header + 16-byte minimum payload). A one-byte debug request needs at least 32 bytes of physical payload after adding guards and rounding, for a 48-byte total block. These figures depend on the ABI, not a hard-coded universal C structure size.

The size-normalization helper centralizes guard overhead, alignment, overflow handling and the minimum payload. A split is permitted only if the remainder can hold another header and the minimum payload.

## Allocation, free and resizing

1. Normalize the request, rejecting zero or unrepresentable sizes as appropriate to the custom API.
2. Search the free list using First Fit; if no block fits, extend the free tail or grow the heap.
3. Validate and unlink the selected block, split if possible, register any remainder, mark the selected block allocated, write optional guards and return the selected block's payload. Higher-alignment requests may split a leading free prefix.
4. On free, validate the pointer and allocated state and optional guard, mark free, merge adjacent free physical neighbors, insert the resulting free block at the head and consider trimming.
5. Realloc first uses existing capacity, then attempts in-place expansion into a free successor or at the program break. If neither works, allocate elsewhere, copy retained data and free the old block only after success. Shrinking releases a valid remainder, merging a free successor first when needed.

The heap grows in 4096-byte chunks. When the tail is free, partial trimming releases whole chunks only if at least 8192 bytes can safely be returned while maintaining a valid remainder. When the entire arena is free, the whole owned range, including initial alignment padding, can be returned. Growth and trimming require the actual break to match the tracked break. Failed system calls must not leave metadata inconsistent. The chunk size and trim threshold are engineering heuristics, not experimentally optimized constants.

Important invariants: all physical blocks are aligned and contiguous within the owned arena; physical backward links and derived forward boundaries agree; adjacent free blocks are coalesced; every free block has exactly one free-list entry; allocated blocks have none; bitmap entries agree with actual physical headers and their state. `validateHeap()` is an internal diagnostic and must be called with exclusive access.

See [flowcharts](FLOWCHARTS.md) for the major operation paths.

## Heap protection and synchronization

The bitmap is mapped independently with anonymous `mmap()` so that allocation metadata does not depend entirely on potentially corrupted heap headers. It uses two bits for each aligned offset: `00` absent, `01` free, `11` allocated, `10` invalid. At 16-byte alignment the raw coverage cost is 2 bits per 16 bytes (1.5625%); actual mapped capacity includes the initial 4096-byte allocation and geometric growth. It is released when the entire heap is released, not shrunk on each partial trim.

Both profiles validate indexed membership, state, physical layout and relevant neighbor/free-list links before using them. Detected invalid pointers, double frees or corrupt links cause a diagnostic abort rather than continuing with inconsistent state. The debug profile adds an address/request-derived canary immediately after requested bytes and stores the request size at the end of the payload. Free blocks are filled with `0xDD` outside their link fields and checked before relevant operations. Neither mechanism prevents arbitrary writes; they detect particular corruptions when checked.

A single pthread mutex protects allocator metadata. This provides straightforward synchronization for concurrent allocation, free and resize, at the expense of serializing operations. It does not synchronize user access to allocated objects.

## Why these design choices?

| Choice | Rationale and cost |
|---|---|
| Real `sbrk()` for payloads | Project requirement; allows observation and return of the program break. Requires exclusive ownership. |
| Independent `mmap()` bitmap | Separates validation metadata from the managed arena; adds mapped overhead. |
| Compact header and reused free payload | Avoids retaining free-list pointers in allocated blocks; imposes a minimum block size. |
| Doubly linked free list + previous physical pointer | Efficient unlink and neighbor coalescing without a full physical scan; links and pointer checks cost space/time. |
| Immediate coalescing | Recombines adjacent holes before later requests; adds work on free. |
| First Fit | Simple policy with lower measured allocation latency than tested alternatives; higher measured fragmentation. |
| In-place realloc | Avoids copying and unnecessary growth; resizing paths need careful metadata updates. |
| One mutex | Simpler than per-block locks, thread caches or multiple arenas; limits scalability. |
| Release/debug profiles | Keeps structural protection in both, while allowing expensive diagnostics when useful. |
| Focused helper functions | Centralizes size calculations, splitting conditions and validation; avoids maintaining duplicated policies. |

### Historical measurements

These results are from development experiments, not measurements of the newly reduced submission tree. All original sources and recorded results remain available at the full-validation tag described below.

| 1,000 requests of 16 B | Earlier layout | Compact layout |
|---|---:|---:|
| Header | 48 B | 16 B |
| Minimum release block | 64 B | 32 B |
| Managed heap growth | 65,536 B | 32,768 B |
| Requested bytes / managed growth | 24.41% | 48.83% |

Heap growth is not total RSS; independent bitmap storage is excluded. The 50% reduction applies to this workload, not all allocations. Later memory measurements reproduced these compact-layout values.

For the mixed strategy workload, First Fit measured 632.85 ns allocation latency, peak managed heap 200,704 B and 85.00% sampled external fragmentation. Best Fit measured 2,611.63 ns, 167,936 B and 51.37%; Bounded Best Fit measured 1,493.01 ns, 176,128 B and 60.99%. We retained First Fit to prioritize latency and simplicity, not because it minimizes fragmentation. These are synthetic single-threaded comparisons.

In-place realloc growth improved measured adjacent growth by 3.31x and trailing growth by 1.87x, with 100% pointer preservation in those workloads. Trailing shrinking reclaimed 32,768 B but cost more time. Chunk-based poison verification reduced median runtime from 36.231 s to 7.511 s (4.82x) in the selected 10,000-object Python workload at identical `-O2` diagnostic flags. The native-glibc comparison showed HMM remained slower: median workload time ratios were 2.97x, 2.04x and 1.38x for small, mixed and bimodal workloads. We do not claim production-grade allocator performance.

## Testing and reproducibility

The retained [`test/main.c`](test/main.c) documents and runs five basic regression scenarios. [Testing report](docs/TESTING.md) records the broader validation scenarios, historical outcomes and reproduction commands. The full verification and benchmark source, experimental patches and results are preserved under the Git tag `hmm-v2-full-validation`. They are deliberately not part of the minimal submission tree.

```sh
git fetch origin tag hmm-v2-full-validation
git worktree add --detach ../custom-HMM-full-validation hmm-v2-full-validation
```

Run the extended targets in that worktree, not this branch. This preserves the ability to reproduce the results without cluttering the main review path.

## Limitations

This is an educational Linux allocator, not a universally compatible or hardened replacement for glibc. It assumes exclusive program-break ownership. It is not async-signal-safe, and a multithreaded `fork()` may inherit a locked mutex; no fork handlers are implemented. First Fit searches linearly, and high-alignment requests can cause avoidable heap growth. Diagnostic heap traversal may be expensive; index capacity persists through partial trimming. The mutex limits scalability. Canaries and poisoning cannot detect every overflow, invalid access, use-after-free or corrupted pointer. Simultaneous failure of old and replacement bitmap unmaps can leak the replacement mapping. Current tests establish evidence for the exercised workloads, not a proof of universal correctness.

## References

- Robert C. Martin, *Clean Code* (2008), chapters on names, functions and emergent design: clear responsibilities, meaningful names and eliminating duplicated rules.
- Eric Freeman and Elisabeth Robson, *Head First Design Patterns*, 2nd ed. (2020): encapsulation and separating responsibilities. No pattern is introduced merely to demonstrate its use.
- Doug Lea, [A Memory Allocator](https://gee.cs.oswego.edu/dl/html/malloc.html): allocator design trade-offs and coalescing.
- GNU C Library, [Replacing malloc](https://sourceware.org/glibc/manual/latest/html_node/Replacing-malloc.html): interface and compatibility requirements.
- Linux manual pages: [malloc(3)](https://man7.org/linux/man-pages/man3/malloc.3.html), [brk(2)](https://man7.org/linux/man-pages/man2/brk.2.html), [mmap(2)](https://man7.org/linux/man-pages/man2/mmap.2.html), [posix_memalign(3)](https://man7.org/linux/man-pages/man3/posix_memalign.3.html), [pthread_mutex_lock(3p)](https://man7.org/linux/man-pages/man3/pthread_mutex_lock.3p.html) and [fork(2)](https://man7.org/linux/man-pages/man2/fork.2.html).

The books inform the design principles; platform documentation informs the technical contracts. The measured decisions are supported by our own experiments, not attributed to the books.
