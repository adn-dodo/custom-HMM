/* Recorded result: PASS in the isolated comment-audit run (make verify-libc).
 * Re-run the test to determine the current result. */

#define _GNU_SOURCE

#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Purpose: Ensure the test exercises HMM, not native malloc.
 * Logic: Resolve HmmAlloc and malloc with dlsym/dladdr and compare their shared-object
 * bases.
 * Expected result: Both symbols exist and originate in the same object.
 */
static void testInterposition(void)
{
    void *allocator = dlsym(RTLD_DEFAULT, "HmmAlloc");
    void *standardMalloc = dlsym(RTLD_DEFAULT, "malloc");

    assert(allocator != NULL);
    assert(standardMalloc != NULL);

    Dl_info allocatorInfo;
    Dl_info mallocInfo;

    assert(dladdr(allocator, &allocatorInfo) != 0);
    assert(dladdr(standardMalloc, &mallocInfo) != 0);

    assert(allocatorInfo.dli_fbase == mallocInfo.dli_fbase);
}

/*
 * Purpose: Check target-glibc zero-size allocation semantics.
 * Logic: Call malloc(0) twice, calloc(0,64), calloc(64,0) and realloc(NULL,0).
 * Expected result: All results are non-NULL and freeable; the two malloc addresses differ.
 */
static void testZeroSize(void)
{
    void *first = malloc(0);
    void *second = malloc(0);
    void *third = calloc(0, 64);
    void *fourth = calloc(64, 0);
    void *fifth = realloc(NULL, 0);

    assert(first && second && third && fourth && fifth);
    assert(first != second);

    free(first);
    free(second);
    free(third);
    free(fourth);
    free(fifth);
}

/*
 * Purpose: Check ordinary libc allocation alignment and writable storage.
 * Logic: Allocate 128 bytes, check max_align_t alignment, fill and read all bytes.
 * Expected result: The pointer is non-NULL, aligned, and all bytes match before free.
 */
static void testAllocation(void)
{
    unsigned char *ptr = malloc(128);

    assert(ptr != NULL);
    assert((uintptr_t)ptr % _Alignof(max_align_t) == 0);

    memset(ptr, 0xAB, 128);

    for (size_t index = 0; index < 128; index++) {
        assert(ptr[index] == 0xAB);
    }

    free(ptr);
}

/*
 * Purpose: Prove calloc clears reused dirty memory, not only fresh pages.
 * Logic: Fill 512 bytes with 0xAB, keep a 64-byte guard filled with 0xCD, free the first
 * and call calloc(32,16).
 * Expected result: The same address is reused, all 512 bytes are zero, and the guard is
 * unchanged.
 */
static void testCalloc(void)
{
    unsigned char *dirty = malloc(512);
    unsigned char *guard = malloc(64);
    assert(dirty && guard);

    memset(dirty, 0xAB, 512);
    memset(guard, 0xCD, 64);

    uintptr_t dirtyAddress = (uintptr_t)dirty;
    free(dirty);

    unsigned char *ptr = calloc(32, 16);
    assert(ptr != NULL);
    assert((uintptr_t)ptr == dirtyAddress);

    for (size_t index = 0; index < 512; index++) {
        assert(ptr[index] == 0);
    }

    for (size_t index = 0; index < 64; index++) {
        assert(guard[index] == 0xCD);
    }

    free(ptr);
    free(guard);
}

/*
 * Purpose: Check oversized requests, multiplication overflow and failed realloc
 * preservation.
 * Logic: Request SIZE_MAX from malloc, calloc(SIZE_MAX,2), then realloc a filled 64-byte
 * object to SIZE_MAX.
 * Expected result: All fail with ENOMEM; the original allocation retains its 64 bytes and
 * remains freeable.
 */
static void testAllocationFailures(void)
{
    volatile size_t huge = SIZE_MAX;

    errno = 0;

    assert(malloc(huge) == NULL);
    assert(errno == ENOMEM);

    errno = 0;

    assert(calloc(huge, 2) == NULL);
    assert(errno == ENOMEM);

    unsigned char *ptr = malloc(64);

    assert(ptr != NULL);

    memset(ptr, 0xCD, 64);

    errno = 0;

    assert(realloc(ptr, huge) == NULL);
    assert(errno == ENOMEM);

    for (size_t index = 0; index < 64; index++) {
        assert(ptr[index] == 0xCD);
    }

    free(ptr);
}

/*
 * Purpose: Check the target-glibc realloc lifecycle.
 * Logic: Allocate via realloc(NULL,64), fill, grow to 4096, shrink to 32, then resize to
 * zero.
 * Expected result: The retained bytes survive both successful resizes and zero-size realloc
 * returns NULL.
 */
static void testRealloc(void)
{
    unsigned char *ptr = realloc(NULL, 64);

    assert(ptr != NULL);

    memset(ptr, 0xEF, 64);

    unsigned char *grown = realloc(ptr, 4096);

    assert(grown != NULL);

    for (size_t index = 0; index < 64; index++) {
        assert(grown[index] == 0xEF);
    }

    unsigned char *shrunk = realloc(grown, 32);

    assert(shrunk != NULL);

    for (size_t index = 0; index < 32; index++) {
        assert(shrunk[index] == 0xEF);
    }

    assert(realloc(shrunk, 0) == NULL);
}

/*
 * Purpose: Ensure free does not overwrite a caller error indicator.
 * Logic: Set errno to EINVAL before freeing 128 bytes and to EBUSY before free(NULL).
 * Expected result: Both calls preserve the respective errno values.
 */
static void testErrnoPreservation(void)
{
    void *ptr = malloc(128);

    assert(ptr != NULL);

    errno = EINVAL;

    free(ptr);

    assert(errno == EINVAL);

    errno = EBUSY;

    free(NULL);

    assert(errno == EBUSY);
}

int main(void)
{
    testInterposition();
    testZeroSize();
    testAllocation();
    testCalloc();
    testAllocationFailures();
    testRealloc();
    testErrnoPreservation();

    puts("Shared-library interposition: PASS");
    puts("Zero-size allocation: PASS");
    puts("Standard alignment: PASS");
    puts("Data integrity: PASS");
    puts("Calloc zero initialization on reused dirty memory: PASS");
    puts("Allocation failure and ENOMEM: PASS");
    puts("Failed realloc preserves data: PASS");
    puts("Realloc semantics: PASS");
    puts("Free preserves errno: PASS");

    return 0;
}
