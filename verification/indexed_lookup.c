/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "Hmm.h"
#include "hmmInternal.h"

#define BLOCK_COUNT 1000
#define BLOCK_SIZE 64

static void compareLookups(const void *payload)
{
    assert(findIndexedBlockByPayload(payload) == findPhysicalBlockByPayload(payload));
}

/*
 * Purpose: Compare fast pointer validation against independent physical traversal.
 * Logic: Allocate 1000 blocks of 64 bytes; compare lookup results for actual pointers,
 * NULL, a stack pointer and misaligned/aligned interior addresses.
 * Expected result: Both implementations agree, actual blocks resolve to their headers, and
 * foreign/interior addresses are rejected.
 */
static void testValidAndInvalidPointers(void)
{
    int foreign = 0;

    compareLookups(NULL);
    compareLookups(&foreign);

    unsigned char *blocks[BLOCK_COUNT];

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        blocks[index] = HmmAlloc(BLOCK_SIZE);

        assert(blocks[index] != NULL);

        compareLookups(blocks[index]);

        assert(findIndexedBlockByPayload(blocks[index]) == payloadToBlock(blocks[index]));
    }

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        compareLookups(blocks[index] + 1);
        compareLookups(blocks[index] + ALIGNMENT);

        assert(findIndexedBlockByPayload(blocks[index] + ALIGNMENT) == NULL);
    }

    assert(findIndexedBlockByPayload(&foreign) == NULL);
    assert(validateHeap());

    for (size_t index = 0; index < BLOCK_COUNT; index++) {
        HmmFree(blocks[index]);
    }

    assert(validateHeap());
}

/*
 * Purpose: Distinguish a free boundary from one that no longer exists.
 * Logic: Allocate three 64-byte blocks; free the middle, then its predecessor, then the
 * guard.
 * Expected result: The middle address identifies a free block before coalescing but is
 * rejected after absorption and complete release.
 */
static void testBlockLifecycle(void)
{
    void *first = HmmAlloc(BLOCK_SIZE);
    void *middle = HmmAlloc(BLOCK_SIZE);
    void *guard = HmmAlloc(BLOCK_SIZE);

    assert(first && middle && guard);

    uintptr_t middleAddress = (uintptr_t)middle;

    HmmFree(middle);

    compareLookups((void *)middleAddress);

    block *released = findIndexedBlockByPayload((void *)middleAddress);

    assert(released != NULL);
    assert(isBlockFree(released));

    HmmFree(first);

    compareLookups((void *)middleAddress);

    assert(findIndexedBlockByPayload((void *)middleAddress) == NULL);

    HmmFree(guard);

    assert(findIndexedBlockByPayload((void *)middleAddress) == NULL);

    assert(validateHeap());
}

/*
 * Purpose: Check local physical relationships and independent registration.
 * Logic: Corrupt the middle block predecessor pointer, predecessor size, successor size,
 * successor backward link and bitmap membership one at a time; restore after each.
 * Expected result: Indexed lookup rejects each fault. Physical traversal still finds a real
 * block missing only from the bitmap; restoration recovers agreement and valid state.
 */
static void testMetadataCorruption(void)
{
    void *first = HmmAlloc(BLOCK_SIZE);
    void *middle = HmmAlloc(BLOCK_SIZE);
    void *guard = HmmAlloc(BLOCK_SIZE);

    assert(first && middle && guard);

    block *firstBlock = payloadToBlock(first);
    block *middleBlock = payloadToBlock(middle);
    block *guardBlock = payloadToBlock(guard);

    /* Corrupted previous physical pointer. */
    block *savedPrevious = middleBlock->previousPhysical;

    middleBlock->previousPhysical = (block *)(uintptr_t)1;

    assert(findIndexedBlockByPayload(middle) == NULL);

    middleBlock->previousPhysical = savedPrevious;

    assert(validateHeap());

    /* Corrupted predecessor size. */
    size_t savedMetadata = firstBlock->sizeAndFlags;

    setBlockSize(firstBlock, BLOCK_SIZE + ALIGNMENT);

    assert(findIndexedBlockByPayload(middle) == NULL);

    firstBlock->sizeAndFlags = savedMetadata;

    assert(validateHeap());

    /* Corrupted successor size. */
    savedMetadata = guardBlock->sizeAndFlags;

    setBlockSize(guardBlock, SIZE_MAX & ~BLOCK_FLAG_MASK);

    assert(findIndexedBlockByPayload(middle) == NULL);

    guardBlock->sizeAndFlags = savedMetadata;

    assert(validateHeap());

    /* Corrupted successor backward pointer. */
    savedPrevious = guardBlock->previousPhysical;

    guardBlock->previousPhysical = NULL;

    assert(findIndexedBlockByPayload(middle) == NULL);

    guardBlock->previousPhysical = savedPrevious;

    assert(validateHeap());

    /* Missing bitmap registration. */
    size_t offset;

    assert(getBlockOffset(middleBlock, &offset));
    assert(unregisterBlockOffset(offset));

    assert(findIndexedBlockByPayload(middle) == NULL);

    /* The independent traversal still finds the block. */
    assert(findPhysicalBlockByPayload(middle) == middleBlock);

    trackPhysicalBlock(middleBlock);

    compareLookups(middle);
    assert(validateHeap());

    HmmFree(first);
    HmmFree(middle);
    HmmFree(guard);

    assert(validateHeap());
}

int main(void)
{
    testValidAndInvalidPointers();
    testBlockLifecycle();
    testMetadataCorruption();

    puts("Reference lookup comparison: PASS");
    puts("Valid pointer identification: PASS");
    puts("Foreign pointer detection: PASS");
    puts("Interior pointer detection: PASS");
    puts("Free block identification: PASS");
    puts("Absorbed block detection: PASS");
    puts("Released heap detection: PASS");
    puts("Previous pointer corruption: PASS");
    puts("Predecessor size corruption: PASS");
    puts("Successor size corruption: PASS");
    puts("Successor link corruption: PASS");
    puts("Missing bitmap registration: PASS");

    printf("Header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
