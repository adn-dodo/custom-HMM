#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SMALL_BLOCKS_ALLOCS_COUNT 1024
#define SMALL_BLOCKS_SIZE         (90 - sizeof(size_t))

#define LARGE_BLOCKS_ALLOCS_COUNT 100
#define LARGE_BLOCKS_SIZE         (1024 - sizeof(size_t))

#define HUGE_BLOCKS_ALLOCS_COUNT  2
#define HUGE_BLOCKS_SIZE          ((50 * 1024) - sizeof(size_t))

#define VALIDATION_WORD           UINT32_C(0xFF55FF55)
#define ARRAY_SIZE                100
#define ARRAY_ELEMENTS_COUNT      (ARRAY_SIZE / sizeof(uint32_t))

#define TINY_BLOCK_SIZE           5
#define REALLOC_WORD_COUNT        4
#define REALLOC_NEW_SIZE          200
#define CALLOC_WORD_COUNT         20

static void freeBlocks(void *blocks[], size_t count)
{
    for (size_t index = 0; index < count; index++) {
        free(blocks[index]);
    }
}

static bool allocateAndFreeBlocks(size_t count, size_t size)
{
    void *blocks[SMALL_BLOCKS_ALLOCS_COUNT];

    for (size_t index = 0; index < count; index++) {
        blocks[index] = malloc(size);

        if (blocks[index] == NULL) {
            freeBlocks(blocks, index);

            fprintf(stderr,
                    "Allocation failed: block %zu, size %zu\n",
                    index, size);

            return false;
        }
    }

    freeBlocks(blocks, count);

    return true;
}

static bool testHeapTrimming(void)
{
    void *initialBreak = sbrk(0);

    if (initialBreak == (void *)-1) {
        perror("sbrk");
        return false;
    }

    if (!allocateAndFreeBlocks(SMALL_BLOCKS_ALLOCS_COUNT,
                               SMALL_BLOCKS_SIZE) ||
        !allocateAndFreeBlocks(LARGE_BLOCKS_ALLOCS_COUNT,
                               LARGE_BLOCKS_SIZE) ||
        !allocateAndFreeBlocks(HUGE_BLOCKS_ALLOCS_COUNT,
                               HUGE_BLOCKS_SIZE)) {
        return false;
    }

    void *finalBreak = sbrk(0);

    if (finalBreak != initialBreak) {
        fprintf(stderr,
                "Unexpected program break: expected %p, got %p\n",
                initialBreak, finalBreak);

        return false;
    }

    return true;
}

static bool testDataIntegrity(void)
{
    void *blocks[LARGE_BLOCKS_ALLOCS_COUNT];

    for (size_t index = 0; index < LARGE_BLOCKS_ALLOCS_COUNT; index++) {
        uint32_t *words = malloc(ARRAY_SIZE);

        if (words == NULL) {
            freeBlocks(blocks, index);

            fprintf(stderr, "Allocation failed: block %zu\n", index);

            return false;
        }

        blocks[index] = words;

        for (size_t word = 0; word < ARRAY_ELEMENTS_COUNT; word++) {
            words[word] = VALIDATION_WORD ^ (uint32_t)index ^
                          ((uint32_t)word << 16);
        }
    }

    for (size_t index = 0; index < LARGE_BLOCKS_ALLOCS_COUNT; index++) {
        const uint32_t *words = blocks[index];

        for (size_t word = 0; word < ARRAY_ELEMENTS_COUNT; word++) {
            uint32_t expected = VALIDATION_WORD ^ (uint32_t)index ^
                                ((uint32_t)word << 16);

            if (words[word] != expected) {
                fprintf(stderr,
                        "Data corrupted: block %zu, word %zu\n",
                        index, word);

                return false;
            }
        }
    }

    freeBlocks(blocks, LARGE_BLOCKS_ALLOCS_COUNT);

    return true;
}

static bool testSmallAllocations(void)
{
    void *blocks[LARGE_BLOCKS_ALLOCS_COUNT];

    for (size_t pass = 0; pass < 2; pass++) {
        for (size_t index = 0; index < LARGE_BLOCKS_ALLOCS_COUNT; index++) {
            blocks[index] = malloc(TINY_BLOCK_SIZE);

            if (blocks[index] == NULL) {
                freeBlocks(blocks, index);

                fprintf(stderr,
                        "Allocation failed: pass %zu, block %zu\n",
                        pass, index);

                return false;
            }

            memset(blocks[index], 0xff, TINY_BLOCK_SIZE);
        }

        for (size_t index = 0; index < LARGE_BLOCKS_ALLOCS_COUNT; index++) {
            const unsigned char *bytes = blocks[index];

            for (size_t byte = 0; byte < TINY_BLOCK_SIZE; byte++) {
                if (bytes[byte] != 0xff) {
                    fprintf(stderr,
                            "Data corrupted: pass %zu, block %zu, byte %zu\n",
                            pass, index, byte);

                    return false;
                }
            }
        }

        freeBlocks(blocks, LARGE_BLOCKS_ALLOCS_COUNT);
    }

    return true;
}

static bool testRealloc(void)
{
    uint32_t *words = malloc(REALLOC_WORD_COUNT * sizeof(*words));

    if (words == NULL) {
        fprintf(stderr, "Initial allocation failed\n");
        return false;
    }

    for (size_t index = 0; index < REALLOC_WORD_COUNT; index++) {
        words[index] = VALIDATION_WORD;
    }

    uint32_t *resized = realloc(words, REALLOC_NEW_SIZE);

    if (resized == NULL) {
        free(words);

        fprintf(stderr, "Reallocation failed\n");

        return false;
    }

    for (size_t index = 0; index < REALLOC_WORD_COUNT; index++) {
        if (resized[index] != VALIDATION_WORD) {
            fprintf(stderr, "Reallocation corrupted word %zu\n", index);
            return false;
        }
    }

    free(resized);

    return true;
}

static bool testCalloc(void)
{
    uint32_t *words = calloc(CALLOC_WORD_COUNT, sizeof(*words));

    if (words == NULL) {
        fprintf(stderr, "Zero-initialized allocation failed\n");
        return false;
    }

    for (size_t index = 0; index < CALLOC_WORD_COUNT; index++) {
        if (words[index] != 0) {
            fprintf(stderr, "Calloc did not initialize word %zu\n", index);
            return false;
        }
    }

    words[2] = VALIDATION_WORD;
    words[3] = VALIDATION_WORD;

    if (words[2] != VALIDATION_WORD || words[3] != VALIDATION_WORD) {
        fprintf(stderr, "Calloc allocation failed write verification\n");
        return false;
    }

    free(words);

    return true;
}

static bool runTest(const char *name, bool (*test)(void))
{
    bool passed = test();

    printf("%s: %s\n", name, passed ? "PASS" : "FAIL");

    return passed;
}

int main(void)
{
    printf("Running HMM regression tests\n");

    if (!runTest("Heap trimming", testHeapTrimming) ||
        !runTest("Data integrity", testDataIntegrity) ||
        !runTest("Small allocations", testSmallAllocations) ||
        !runTest("Realloc", testRealloc) ||
        !runTest("Calloc", testCalloc)) {
        return EXIT_FAILURE;
    }

    printf("All regression tests passed\n");

    return EXIT_SUCCESS;
}
