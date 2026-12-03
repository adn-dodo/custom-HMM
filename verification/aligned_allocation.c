/* Recorded result: PASS in the isolated comment-audit run (make verify-libc).
 * Re-run the test to determine the current result. */

#define _GNU_SOURCE

#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Purpose: Check that posix_memalign is provided by HMM.
 * Logic: Resolve HmmAlloc and posix_memalign and compare their shared-object bases.
 * Expected result: Both symbols exist and share the same origin.
 */
static void testInterposition(void)
{
    void *allocator = dlsym(RTLD_DEFAULT, "HmmAlloc");
    void *aligned = dlsym(RTLD_DEFAULT, "posix_memalign");

    Dl_info allocatorInfo;
    Dl_info alignedInfo;

    assert(allocator != NULL);
    assert(aligned != NULL);

    assert(dladdr(allocator, &allocatorInfo) != 0);
    assert(dladdr(aligned, &alignedInfo) != 0);

    assert(allocatorInfo.dli_fbase == alignedInfo.dli_fbase);
}

/*
 * Purpose: Cover diverse alignment and size combinations.
 * Logic: Cross ten alignments from 8 to 8192 with six sizes (1, 13, 64, 127, 1024, 4097);
 * check addresses and write/read requested bytes.
 * Expected result: All 60 requests succeed, alignment and data checks pass, and normal free
 * works.
 */
static void testAlignment(void)
{
    const size_t alignments[] = {8, 16, 32, 64, 128, 256, 512, 1024, 4096, 8192};

    const size_t sizes[] = {1, 13, 64, 127, 1024, 4097};

    for (size_t index = 0; index < sizeof(alignments) / sizeof(alignments[0]); index++) {

        for (size_t item = 0; item < sizeof(sizes) / sizeof(sizes[0]); item++) {

            void *guard = malloc(37);
            assert(guard != NULL);

            void *ptr = NULL;

            errno = EBUSY;

            assert(posix_memalign(&ptr, alignments[index], sizes[item]) == 0);

            assert(errno == EBUSY);
            assert(ptr != NULL);

            assert((uintptr_t)ptr % alignments[index] == 0);

            memset(ptr, 0xAB, sizes[item]);

            unsigned char *data = ptr;

            for (size_t byte = 0; byte < sizes[item]; byte++) {
                assert(data[byte] == 0xAB);
            }

            free(ptr);
            free(guard);
        }
    }
}

/*
 * Purpose: Verify the distinct posix_memalign failure contract.
 * Logic: Request alignments 24 and 0 and an oversized allocation with a sentinel output
 * pointer and preset errno.
 * Expected result: Invalid alignments return EINVAL, oversize returns ENOMEM, and output
 * pointer/errno remain unchanged.
 */
static void testInvalidRequests(void)
{
    int sentinel = 0;
    void *ptr = &sentinel;

    errno = EBUSY;

    assert(posix_memalign(&ptr, 24, 128) == EINVAL);
    assert(ptr == &sentinel);
    assert(errno == EBUSY);

    assert(posix_memalign(&ptr, 0, 128) == EINVAL);
    assert(ptr == &sentinel);

    volatile size_t huge = SIZE_MAX;

    assert(posix_memalign(&ptr, 64, huge) == ENOMEM);
    assert(ptr == &sentinel);
    assert(errno == EBUSY);
}

/*
 * Purpose: Verify a specially aligned allocation can be resized by ordinary realloc.
 * Logic: Allocate 128 bytes at alignment 4096, fill, then realloc to 8192.
 * Expected result: A valid allocation retains the first 128 bytes and can be freed;
 * extended alignment after realloc is not required.
 */
static void testRealloc(void)
{
    void *ptr = NULL;

    assert(posix_memalign(&ptr, 4096, 128) == 0);

    memset(ptr, 0xCD, 128);

    unsigned char *resized = realloc(ptr, 8192);

    assert(resized != NULL);

    for (size_t index = 0; index < 128; index++) {
        assert(resized[index] == 0xCD);
    }

    free(resized);
}

/*
 * Purpose: Check zero-size aligned allocation for the target implementation.
 * Logic: Call posix_memalign with alignment 64 and size zero.
 * Expected result: Success, a non-NULL aligned pointer and normal free.
 */
static void testZeroSize(void)
{
    void *ptr = NULL;

    assert(posix_memalign(&ptr, 64, 0) == 0);
    assert(ptr != NULL);
    assert((uintptr_t)ptr % 64 == 0);

    free(ptr);
}

int main(void)
{
    testInterposition();
    testAlignment();
    testInvalidRequests();
    testRealloc();
    testZeroSize();

    puts("Aligned allocation interposition: PASS");
    puts("60 alignment and size combinations: PASS");
    puts("Aligned allocation data integrity: PASS");
    puts("Aligned allocation free compatibility: PASS");
    puts("Invalid alignment handling: PASS");
    puts("Oversized allocation handling: PASS");
    puts("Output pointer preservation on failure: PASS");
    puts("Errno preservation: PASS");
    puts("Aligned allocation realloc compatibility: PASS");
    puts("Zero-size aligned allocation: PASS");

    return 0;
}
