/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#define _DEFAULT_SOURCE

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "Hmm.h"

#define BLOCK_COUNT 1000
#define BLOCK_SIZE 16

/*
 * Purpose: Exercise tiny blocks when free-list links share the freed payload.
 * Logic: Allocate 1000 one-byte objects, check alignment and capacity, write distinct bytes
 * and verify them before freeing.
 * Expected result: All requests succeed, bytes remain intact and the break returns to its
 * initial value.
 */
static void testSmallAllocations(void)
{
    void *initialBreak = sbrk(0);
    assert(initialBreak != (void *)-1);

    unsigned char *blocks[BLOCK_COUNT];

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        blocks[index] = HmmAlloc(1);

        assert(blocks[index] != NULL);
        assert((uintptr_t)blocks[index] % _Alignof(max_align_t) == 0);
        assert(hmmSize(blocks[index]) >= 1);

        blocks[index][0] = (unsigned char)(index % 251);
    }

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        assert(blocks[index][0] == (unsigned char)(index % 251));
    }

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        HmmFree(blocks[index]);
    }

    assert(sbrk(0) == initialBreak);
}

/*
 * Purpose: Verify merging on both sides of a freed block.
 * Logic: Allocate three 16-byte blocks plus a live guard; free the first, third and middle,
 * then request 80 bytes.
 * Expected result: The combined block is reused at the first address, the guard is intact
 * and cleanup restores the break.
 */
static void testBidirectionalCoalescing(void)
{
    void *initialBreak = sbrk(0);
    assert(initialBreak != (void *)-1);

    unsigned char *first = HmmAlloc(BLOCK_SIZE);
    unsigned char *middle = HmmAlloc(BLOCK_SIZE);
    unsigned char *last = HmmAlloc(BLOCK_SIZE);
    unsigned char *guard = HmmAlloc(BLOCK_SIZE);

    assert(first && middle && last && guard);

    uintptr_t firstAddress = (uintptr_t)first;

    memset(guard, 0xAB, BLOCK_SIZE);

    HmmFree(first);
    HmmFree(last);
    HmmFree(middle);

    unsigned char *merged = HmmAlloc(80);

    assert(merged != NULL);
    assert((uintptr_t)merged == firstAddress);
    assert(hmmSize(merged) >= 80);

    memset(merged, 0xCD, 80);

    for (size_t index = 0; index < BLOCK_SIZE; index++) {
        assert(guard[index] == 0xAB);
    }

    HmmFree(merged);
    HmmFree(guard);

    assert(sbrk(0) == initialBreak);
}

/*
 * Purpose: Verify a freed minimum-size block can be reused.
 * Logic: Free a 16-byte allocation while a guard stays live, then request 16 bytes again.
 * Expected result: The original address is reused, data checks pass and cleanup restores
 * the break.
 */
static void testFreeBlockReuse(void)
{
    void *initialBreak = sbrk(0);
    assert(initialBreak != (void *)-1);

    unsigned char *first = HmmAlloc(BLOCK_SIZE);
    unsigned char *guard = HmmAlloc(BLOCK_SIZE);

    assert(first && guard);

    uintptr_t firstAddress = (uintptr_t)first;

    memset(first, 0xAA, BLOCK_SIZE);
    memset(guard, 0xBB, BLOCK_SIZE);

    HmmFree(first);

    unsigned char *reused = HmmAlloc(BLOCK_SIZE);

    assert(reused != NULL);
    assert((uintptr_t)reused == firstAddress);

    memset(reused, 0xCC, BLOCK_SIZE);

    for (size_t index = 0; index < BLOCK_SIZE; index++) {
        assert(reused[index] == 0xCC);
        assert(guard[index] == 0xBB);
    }

    HmmFree(reused);
    HmmFree(guard);

    assert(sbrk(0) == initialBreak);
}

int main(void)
{
    testSmallAllocations();
    testBidirectionalCoalescing();
    testFreeBlockReuse();

    puts("Small allocations: PASS");
    puts("Alignment: PASS");
    puts("Data integrity: PASS");
    puts("Bidirectional coalescing: PASS");
    puts("Free-block reuse: PASS");
    puts("Complete heap release: PASS");

    return 0;
}
