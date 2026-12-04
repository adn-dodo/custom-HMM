# Memory layout

The following byte examples assume the tested 64-bit Linux ABI: `sizeof(size_t) = 8`, `sizeof(void *) = 8`, `_Alignof(max_align_t) = 16`. The code derives aligned header and minimum payload sizes from the ABI; exact sizes are not universal.

## 1. Arena and physical blocks

```text
initialProgramBreak                               programBreak
        |                                                |
        v                                                v
        [optional padding][header A][payload A][header B][payload B]
                           ^                   ^
                           |                   |
                           +--- previousPhysical in B
```

This arena is contiguous and managed with real `sbrk()`. Initial padding aligns the first header. A block's stored size is the physical payload capacity, excluding its header. The next physical header is at `header_address + HEADER_SIZE + payload_capacity`; if that equals the managed end there is no next block. The previous physical block is stored explicitly. The independent bitmap is not in this arena.

## 2. Compact header

```c
typedef struct block {
    size_t sizeAndFlags;
    struct block *previousPhysical;
} block;
```

```text
Header offset:   0                       8                     16
                 +-----------------------+----------------------+
                 | sizeAndFlags          | previousPhysical     |
                 +-----------------------+----------------------+
                                                               payload
```

`HEADER_SIZE` is `sizeof(block)` rounded up to `ALIGNMENT`. The size is aligned, so low bits can represent flags without losing payload capacity information. With 16-byte alignment, the low four bits are reserved; bit 0 is set for free and clear for allocated, and the remaining reserved bits must be zero. `getBlockSize` masks off all reserved bits. `setBlockSize` preserves them; transitions update the independent bitmap before changing the header flag.

Example: a 64-byte payload has `sizeAndFlags = 0x40` when allocated and `0x41` when free. Both decode to 64 bytes. No separate footer or stored next-physical pointer is needed.

## 3. Allocated vs free payload

```text
Release, allocated:
+----------------------+------------------------------------------+
| header (16 B)        | caller data and possible capacity slack   |
+----------------------+------------------------------------------+

Free (same physical block):
+----------------------+------------+------------+----------------+
| header (16 B)        | prevFree   | nextFree   | remaining      |
|                      | (8 B)      | (8 B)      | free payload   |
+----------------------+------------+------------+----------------+
```

The first 16 bytes of freed payload hold `FreeLinks`, not additional per-allocation header fields. The links are live metadata only while free. In debug, the remainder of free payload is poisoned with `0xDD`; release does not poison. When allocated again, the former link space becomes ordinary payload.

Minimum payload is `sizeof(FreeLinks)` rounded to alignment (16 bytes here). Minimum total release block is 32 bytes. Even a one-byte request reserves enough physical payload to become a valid free block later. Splitting requires at least `HEADER_SIZE + MIN_PAYLOAD_SIZE` left over; otherwise the selected block retains its slack.

## 4. Request normalization and debug guards

For a nonzero request R, the simplified `requiredPayloadSize` computes:

```text
P = max(MIN_PAYLOAD_SIZE, round_up(R + G, ALIGNMENT))
minimum block footprint = HEADER_SIZE + P
```

G is zero in release, or `sizeof(uint64_t) + sizeof(size_t)` in debug (16 bytes here). Overflow is rejected before using the result. Actual capacity may be greater than P when the remainder cannot be split. Zero and invalid requests are handled at API boundaries.

Debug stores an eight-byte canary immediately after the requested bytes and a requested-length field at the end of the physical payload. Any slack lies between them. These fields are accessed via `memcpy`, including when the canary is unaligned.

```text
Debug allocation of 20 B, with 48 B physical payload (no extra slack):
header      user bytes            canary       slack       length
[0..15]     [16..35]              [36..43]     [44..55]    [56..63]
 16 B          20 B                  8 B          12 B        8 B
```

This places the guard at the logical request boundary rather than at the rounded capacity boundary. Debug `hmmSize` returns the recorded request; release returns physical payload capacity.

| Request | Release payload / minimum total | Debug payload / minimum total |
|---:|---:|---:|
| 1 B | 16 / 32 B | 32 / 48 B |
| 16 B | 16 / 32 B | 32 / 48 B |
| 20 B | 32 / 48 B | 48 / 64 B |
| 64 B | 64 / 80 B | 80 / 96 B |
| 1024 B | 1024 / 1040 B | 1040 / 1056 B |

## 5. Split and coalesce example

Suppose a detached 128-byte free payload is selected for a 64-byte release request. The old total is 144 bytes. After splitting:

```text
Before: [header 16][           payload 128            ] = 144
After:  [header 16][payload 64][header 16][payload 48] = 144
```

The remainder's previous pointer refers to the allocated block, and the next block (if any) points back to the remainder. A new index entry is registered for the remainder, which is inserted into the free list. Freeing the allocation while the remainder is still free can merge them back into a 128-byte payload; the absorbed header's 16 bytes are recovered into the merged payload and its index entry is removed.

## 6. Independent block index

Each possible aligned header offset from the aligned arena start has a two-bit slot. Four slots fit into one byte. The low bit means registered; the upper bit represents allocated state when registered.

| Bits (high to low) | Meaning |
|---|---|
| `00` | No registered block header |
| `01` | Registered free block |
| `11` | Registered allocated block |
| `10` | Invalid state (not recognized as registered) |

For header offset O:

```text
slot       = O / ALIGNMENT
byte_index = slot / 4
shift      = 2 * (slot % 4)
```

Example: for aligned headers at offsets 0 and 32, with the first allocated and second free, the first bitmap byte holds `11` at slot 0 and `01` at slot 2; with the other slots clear the byte is `0x13`.

At 16-byte alignment the theoretical index density is 2 bits per 16 bytes of arena address range, or one byte per 64 bytes (1.5625%). The actual mapping starts at 4096 bytes and expands geometrically; partial trimming does not shrink its capacity. A 256 KiB aligned range needs 4096 bytes of index; a small arena still starts with that capacity. Mapping capacity, virtual memory, committed/resident memory and managed break growth are different quantities. Temporary expansion also requires both mappings during copying.

The index is allocated with anonymous `mmap`, independent of allocator-managed data and libc allocation. New header registration occurs on creation or splitting; coalescing and complete tail removal unregister absorbed headers; complete arena release drops the mapping. It is independent redundancy, not a memory-protected or cryptographic shadow region.

## 7. Measured footprint vs calculated overhead

The previous header was 48 bytes; the new header is 16 bytes on this ABI (66.7% header reduction). The minimum release block shrank from 64 to 32 bytes, not from 48 to 16 bytes. For 1,000 16-byte requests, managed growth fell from 65,536 to 32,768 bytes. This includes chunk rounding and excludes index mapping and other process memory. See [benchmarks](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/README.md) for the full batch results and [design decisions](DESIGN_DECISIONS.md) for the rationale. No claim is made that every workload uses half as much memory.
