#ifndef HMM_TEST_EXPECT_ABORT_H
#define HMM_TEST_EXPECT_ABORT_H

#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/*
 * Purpose: Avoid false passes in intentional corruption tests.
 * Logic: Run the scenario in a child, capture stderr and wait for termination.
 * Expected result: SIGABRT and the exact expected diagnostic, with no truncation.
 * A setup assertion, normal exit or unrelated signal does not count as a pass.
 */
static void expectHeapAbort(void (*run)(int), int scenario, const char *expected)
{
    int descriptors[2];
    assert(pipe(descriptors) == 0);

    pid_t child = fork();
    assert(child >= 0);

    if (child == 0) {
        assert(close(descriptors[0]) == 0);
        assert(dup2(descriptors[1], STDERR_FILENO) == STDERR_FILENO);
        if (descriptors[1] != STDERR_FILENO) {
            assert(close(descriptors[1]) == 0);
        }

        run(scenario);
        _exit(1);
    }

    assert(close(descriptors[1]) == 0);

    char diagnostic[512];
    size_t used = 0;
    bool truncated = false;
    char buffer[128];

    for (;;) {
        ssize_t count = read(descriptors[0], buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) {
            continue;
        }
        assert(count >= 0);
        if (count == 0) {
            break;
        }
        if ((size_t)count > sizeof(diagnostic) - 1 - used) {
            truncated = true;
        } else if (!truncated) {
            memcpy(diagnostic + used, buffer, (size_t)count);
            used += (size_t)count;
        }
    }
    diagnostic[used] = '\0';
    assert(close(descriptors[0]) == 0);

    int status;
    pid_t result;
    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    assert(result == child);

    if (!WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT || truncated ||
        strcmp(diagnostic, expected) != 0) {
        fprintf(stderr, "Scenario %d: expected SIGABRT and %s", scenario, expected);
        fprintf(stderr, "Received wait status %d and diagnostic: %s\n", status, diagnostic);
        assert(false);
    }
}

#endif
