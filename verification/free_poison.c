/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"
#include "expect_abort.h"

#if !HMM_ENABLE_POISON
#error "This test requires freed-memory poisoning"
#endif

typedef enum {
    CORRUPTED_REUSE,
    CORRUPTED_COALESCING,
    CORRUPTED_TAIL_GROWTH,
    CORRUPTED_TAIL_TRIM
} TestCase;

static void corruptFreedPayload(block *current)
{
    assert(getBlockSize(current) > sizeof(FreeLinks));

    volatile unsigned char *payload = blockToPayload(current);

    payload[sizeof(FreeLinks)] ^= 0xFF;
}

/*
 * Purpose: Check that poisoned free space is checked before each operation that consumes or
 * changes it.
 * Logic: Allocate three 64-byte blocks. Corrupt the freed middle block before allocation or
 * coalescing, or corrupt the free tail before growth or trimming.
 * Expected result: Each child aborts with the exact freed-memory corruption diagnostic.
 */
static void runCorruption(TestCase scenario)
{
    void *first = HmmAlloc(64);
    void *second = HmmAlloc(64);
    void *guard = HmmAlloc(64);

    assert(first && second && guard);

    if (scenario == CORRUPTED_TAIL_GROWTH || scenario == CORRUPTED_TAIL_TRIM) {
        block *tail = heapState.lastPhysicalBlock;

        assert(isBlockFree(tail));

        corruptFreedPayload(tail);

        if (scenario == CORRUPTED_TAIL_GROWTH) {
            (void)growHeap(2 * HEAP_CHUNK_SIZE);
        } else {
            trimHeap();
        }

        return;
    }

    block *released = payloadToBlock(second);

    HmmFree(second);

    assert(isBlockFree(released));

    corruptFreedPayload(released);

    if (scenario == CORRUPTED_REUSE) {
        (void)HmmAlloc(64);
    } else {
        HmmFree(first);
    }
}

static void runAbortScenario(int scenario)
{
    runCorruption((TestCase)scenario);
}

static void expectAbort(TestCase scenario)
{
    expectHeapAbort(runAbortScenario, scenario, "HMM: freed-memory corruption detected\n");
}

/*
 * Purpose: Verify that intact poison does not prevent ordinary reuse, growth or trimming.
 * Logic: Free a guarded 64-byte block, corrupt and restore its poison, reuse it, allocate
 * three chunks, then free while checking live guard bytes.
 * Expected result: Validation rejects only the corrupted state; reuse returns the original
 * address, guard data survives and final break/index are restored.
 */
static void testNormalOperations(void)
{
    void *initialBreak = sbrk(0);

    assert(initialBreak != (void *)-1);

    void *first = HmmAlloc(64);
    void *second = HmmAlloc(64);
    void *guard = HmmAlloc(64);

    assert(first && second && guard);

    memset(first, 0xAB, 64);
    memset(second, 0xCD, 64);
    memset(guard, 0xEF, 64);

    uintptr_t secondAddress = (uintptr_t)second;

    block *released = payloadToBlock(second);

    HmmFree(second);

    assert(hasValidFreePoison(released));
    assert(validateHeap());

    /* Test diagnostic detection and restoration. */
    corruptFreedPayload(released);

    assert(!validateHeap());

    poisonFreePayloadFrom(released, sizeof(FreeLinks));

    assert(validateHeap());

    /* Reuse an intact poisoned block. */
    void *reused = HmmAlloc(64);

    assert(reused != NULL);
    assert((uintptr_t)reused == secondAddress);

    memset(reused, 0x12, 64);

    /* Force heap extension. */
    void *large = HmmAlloc(3 * HEAP_CHUNK_SIZE);

    assert(large != NULL);
    assert(validateHeap());

    /* Exercise trimming and coalescing. */
    HmmFree(large);
    assert(validateHeap());

    HmmFree(first);
    assert(validateHeap());

    HmmFree(reused);
    assert(validateHeap());

    unsigned char *data = guard;

    for (size_t index = 0; index < 64; index++) {
        assert(data[index] == 0xEF);
    }

    HmmFree(guard);

    assert(validateHeap());
    assert(sbrk(0) == initialBreak);
    assert(getBlockIndexCapacity() == 0);
}

/*
 * Purpose: Check the chunked memcmp scanner at edges and short final chunks.
 * Logic: Allocate sizes 1, 16, 240, 256, 272, 512, 528 and 2048 with a live guard. After
 * free, flip and restore individual protected bytes at offsets around 256/512 and the last
 * byte, skipping out-of-range offsets.
 * Expected result: Every in-range corruption is rejected, restored bytes pass, and final
 * heap validation succeeds.
 */
static void testPoisonScanBoundaries(void)
{
    const size_t sizes[] = {1, 16, 240, 256, 272, 512, 528, 2048};

    for (size_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index++) {

        void *ptr = HmmAlloc(sizes[index]);
        void *guard = HmmAlloc(64);

        assert(ptr != NULL);
        assert(guard != NULL);

        block *current = payloadToBlock(ptr);

        HmmFree(ptr);

        assert(hasValidFreePoison(current));

        unsigned char *payload = blockToPayload(current);

        size_t size = getBlockSize(current);

        const size_t offsets[] = {sizeof(FreeLinks),       sizeof(FreeLinks) + 1,
                                  sizeof(FreeLinks) + 255, sizeof(FreeLinks) + 256,
                                  sizeof(FreeLinks) + 257, sizeof(FreeLinks) + 511,
                                  sizeof(FreeLinks) + 512, size - 1};

        for (size_t offsetIndex = 0; offsetIndex < sizeof(offsets) / sizeof(offsets[0]);
             offsetIndex++) {

            size_t offset = offsets[offsetIndex];

            if (offset < sizeof(FreeLinks) || offset >= size) {
                continue;
            }

            unsigned char original = payload[offset];

            payload[offset] ^= 0xFF;

            assert(!hasValidFreePoison(current));

            payload[offset] = original;

            assert(hasValidFreePoison(current));
        }

        assert(validateHeap());

        HmmFree(guard);

        assert(validateHeap());
    }
}

int main(void)
{
    testPoisonScanBoundaries();

    puts("Poison verification boundaries: PASS");

    struct rlimit limit = {0, 0};

    assert(setrlimit(RLIMIT_CORE, &limit) == 0);

    expectAbort(CORRUPTED_REUSE);
    expectAbort(CORRUPTED_COALESCING);
    expectAbort(CORRUPTED_TAIL_GROWTH);
    expectAbort(CORRUPTED_TAIL_TRIM);

    testNormalOperations();

    puts("Freed-memory corruption before reuse: PASS");
    puts("Freed-memory corruption before coalescing: PASS");
    puts("Freed-memory corruption before growth: PASS");
    puts("Freed-memory corruption before trimming: PASS");
    puts("Diagnostic poison validation: PASS");
    puts("Normal block reuse: PASS");
    puts("Heap growth and trimming: PASS");
    puts("Live data integrity: PASS");
    puts("Complete heap release: PASS");

    printf("Header size: %zu bytes\n", (size_t)HEADER_SIZE);

    return 0;
}
