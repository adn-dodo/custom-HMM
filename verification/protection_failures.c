/* Recorded result: PASS in the isolated comment-audit run (make verify).
 * Re-run the test to determine the current result. */

#define _DEFAULT_SOURCE

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/resource.h>
#include <unistd.h>

#include "Hmm.h"
#include "hmmInternal.h"
#include "expect_abort.h"

typedef enum {
    FOREIGN_POINTER,
    MISALIGNED_POINTER,
    INTERIOR_POINTER,
    DOUBLE_FREE,
    ABSORBED_BLOCK,
    RELEASED_HEAP,
    INVALID_REALLOC,
    INVALID_SIZE,
    INVALID_NEXT,
    INVALID_PREVIOUS,
    LINK_TO_ALLOCATED_BLOCK,
    BROKEN_BACKWARD_LINK,
    SELF_LOOP,
    CORRUPTED_UNLINK,
    CORRUPTED_TAIL_GROW,
    CORRUPTED_TAIL_TRIM
} TestCase;

/*
 * Purpose: Ensure only actual live allocation boundaries are accepted by public operations.
 * Logic: Pass stack, misaligned or aligned interior pointers; repeat a free before
 * coalescing, after absorption or after complete heap release; pass an interior pointer to
 * realloc/size.
 * Expected result: The child aborts with the corresponding exact invalid-pointer or freed-
 * block message.
 */
static void testInvalidPointer(TestCase scenario)
{
    /* A saved address from the completely released heap must not be accepted. */
    if (scenario == RELEASED_HEAP) {
        void *ptr = HmmAlloc(64);

        if (ptr == NULL) {
            _exit(2);
        }

        uintptr_t address = (uintptr_t)ptr;

        HmmFree(ptr);
        HmmFree((void *)address);

        return;
    }

    unsigned char *first = HmmAlloc(64);
    unsigned char *middle = HmmAlloc(64);
    unsigned char *guard = HmmAlloc(64);

    if (!first || !middle || !guard) {
        _exit(2);
    }

    int foreign = 0;
    uintptr_t middleAddress = (uintptr_t)middle;

    switch (scenario) {
    /* A stack address is not owned by HMM. */
    case FOREIGN_POINTER:
        HmmFree(&foreign);
        break;

    /* An address one byte into a payload is not a valid boundary. */
    case MISALIGNED_POINTER:
        HmmFree(first + 1);
        break;

    /* Alignment alone does not establish a block boundary. */
    case INTERIOR_POINTER:
        HmmFree(first + ALIGNMENT);
        break;

    /* A still-registered free block must be rejected as already free. */
    case DOUBLE_FREE:
        HmmFree(middle);
        HmmFree((void *)middleAddress);
        break;

    /* Coalescing removes the old middle header; its old address is invalid. */
    case ABSORBED_BLOCK:
        HmmFree(middle);
        HmmFree(first);
        HmmFree((void *)middleAddress);
        break;

    /* Realloc must reject an aligned interior pointer. */
    case INVALID_REALLOC:
        (void)hmmReAlloc(first + ALIGNMENT, 128);
        break;

    /* The size query must reject an aligned interior pointer. */
    case INVALID_SIZE:
        (void)hmmSize(first + ALIGNMENT);
        break;

    default:
        _exit(2);
    }
}

/*
 * Purpose: Reject damaged free-list links before unsafe traversal or unlinking.
 * Logic: Create two separated free blocks with live guards, then corrupt one link (invalid
 * address, allocated target, missing reciprocal link or self-loop); allocate or explicitly
 * unlink.
 * Expected result: The child aborts with the exact free-list diagnostic instead of
 * following the bad link.
 */
static void testFreeListCorruption(TestCase scenario)
{
    void *first = HmmAlloc(64);
    void *guard = HmmAlloc(64);
    void *second = HmmAlloc(64);
    void *lastGuard = HmmAlloc(64);

    if (!first || !guard || !second || !lastGuard) {
        _exit(2);
    }

    block *firstBlock = payloadToBlock(first);
    block *secondBlock = payloadToBlock(second);
    block *guardBlock = payloadToBlock(guard);

    HmmFree(first);
    HmmFree(second);

    if (heapState.freeListHead != secondBlock) {
        _exit(2);
    }

    FreeLinks *firstLinks = getFreeLinks(firstBlock);
    FreeLinks *secondLinks = getFreeLinks(secondBlock);

    switch (scenario) {
    /* Reject an invalid forward link before dereferencing it. */
    case INVALID_NEXT:
        secondLinks->nextFree = (block *)(uintptr_t)1;
        break;

    /* Reject an invalid backward link before dereferencing it. */
    case INVALID_PREVIOUS:
        secondLinks->previousFree = (block *)(uintptr_t)1;
        break;

    /* A free-list entry must not point at an allocated block. */
    case LINK_TO_ALLOCATED_BLOCK:
        secondLinks->nextFree = guardBlock;
        break;

    /* The next entry must point back to its predecessor. */
    case BROKEN_BACKWARD_LINK:
        firstLinks->previousFree = NULL;
        break;

    /* A node must not link to itself. */
    case SELF_LOOP:
        secondLinks->nextFree = secondBlock;
        break;

    /* Direct unlink must validate links independently of search. */
    case CORRUPTED_UNLINK:
        secondLinks->nextFree = (block *)(uintptr_t)1;
        removeFreeBlock(secondBlock);
        return;

    default:
        _exit(2);
    }

    (void)HmmAlloc(32);
}

/*
 * Purpose: Reject a corrupt cached tail before changing the program break.
 * Logic: Allocate 64 bytes, replace lastPhysicalBlock with address 1 and call growth or
 * trimming.
 * Expected result: Each child aborts with the corrupted-heap-tail diagnostic.
 */
static void testTailCorruption(TestCase scenario)
{
    void *ptr = HmmAlloc(64);

    if (ptr == NULL) {
        _exit(2);
    }

    heapState.lastPhysicalBlock = (block *)(uintptr_t)1;

    if (scenario == CORRUPTED_TAIL_GROW) {
        (void)growHeap(8192);
    } else {
        trimHeap();
    }
}

static void runScenario(TestCase scenario)
{
    if (scenario <= INVALID_SIZE) {
        testInvalidPointer(scenario);
    } else if (scenario <= CORRUPTED_UNLINK) {
        testFreeListCorruption(scenario);
    } else {
        testTailCorruption(scenario);
    }
}

static void runAbortScenario(int scenario)
{
    runScenario((TestCase)scenario);
}

static void expectAbort(TestCase scenario)
{
    const char *expected = "HMM: invalid pointer or corrupted heap\n";

    if (scenario == DOUBLE_FREE) {
        expected = "HMM: operation on a freed block\n";
    } else if (scenario >= INVALID_NEXT && scenario <= CORRUPTED_UNLINK) {
        expected = "HMM: free-list corruption detected\n";
    } else if (scenario >= CORRUPTED_TAIL_GROW) {
        expected = "HMM: corrupted heap tail\n";
    }

    expectHeapAbort(runAbortScenario, scenario, expected);
}

int main(void)
{
    struct rlimit limit = {0, 0};

    assert(setrlimit(RLIMIT_CORE, &limit) == 0);

    const char *names[] = {"Foreign pointer",
                           "Misaligned pointer",
                           "Interior pointer",
                           "Double free",
                           "Absorbed block",
                           "Released heap",
                           "Invalid realloc",
                           "Invalid size",
                           "Invalid next pointer",
                           "Invalid previous pointer",
                           "Link to allocated block",
                           "Broken backward link",
                           "Self-loop",
                           "Corrupted unlink",
                           "Corrupted heap tail during growth",
                           "Corrupted heap tail during trimming"};

    const size_t count = sizeof(names) / sizeof(names[0]);

    for (size_t index = 0; index < count; index++) {
        expectAbort((TestCase)index);
    }

    /* Valid NULL operations must not trigger corruption protection. */
    HmmFree(NULL);
    assert(hmmSize(NULL) == 0);

    void *ptr = hmmReAlloc(NULL, 64);

    assert(ptr != NULL);
    HmmFree(ptr);

    assert(validateHeap());

    for (size_t index = 0; index < count; index++) {
        printf("%s: PASS\n", names[index]);
    }

    puts("Valid NULL operations: PASS");
    puts("Final heap integrity: PASS");

    return 0;
}
