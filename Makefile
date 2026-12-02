CC := gcc
AR := ar
ARFLAGS := rcs

SRC_DIR := src
INC_DIR := inc
BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj
DEP_DIR := $(BUILD_DIR)/dep
LIB_DIR := $(BUILD_DIR)/lib
TEST_DIR := test

SRCS := $(wildcard $(SRC_DIR)/*.c)
CORE_SRCS := $(filter-out $(SRC_DIR)/heapWrappers.c,$(SRCS))
OBJS := $(SRCS:$(SRC_DIR)/%.c=$(OBJ_DIR)/%.o)
DEPS := $(SRCS:$(SRC_DIR)/%.c=$(DEP_DIR)/%.d)
LIB := $(LIB_DIR)/libhmm.a
SHARED_LIB := $(LIB_DIR)/libhmm.so
TEST_APP := $(BUILD_DIR)/hmm_test
VERIFY_APP := $(BUILD_DIR)/break_patterns
COMPACT_TEST_APP := $(BUILD_DIR)/compact_metadata
HEAP_INTEGRITY_APP := $(BUILD_DIR)/heap_integrity
BLOCK_INDEX_APP := $(BUILD_DIR)/block_index
BLOCK_INDEX_LIFECYCLE_APP := $(BUILD_DIR)/block_index_lifecycle
INDEXED_LOOKUP_APP := $(BUILD_DIR)/indexed_lookup
PROTECTION_FAILURES_APP := $(BUILD_DIR)/protection_failures
ALLOCATION_STATE_APP := $(BUILD_DIR)/allocation_state
ALLOCATION_GUARD_APP := $(BUILD_DIR)/allocation_guard
FREE_POISON_APP := $(BUILD_DIR)/free_poison
THREAD_TEST_APP := $(BUILD_DIR)/thread_safety
THREAD_DEBUG_APP := $(BUILD_DIR)/thread_safety_debug
REALLOC_GROWTH_APP := $(BUILD_DIR)/realloc_growth
REALLOC_GROWTH_DEBUG_APP := $(BUILD_DIR)/realloc_growth_debug
REALLOC_SHRINK_APP := $(BUILD_DIR)/realloc_shrink
REALLOC_SHRINK_DEBUG_APP := $(BUILD_DIR)/realloc_shrink_debug
REALLOC_TAIL_APP := $(BUILD_DIR)/realloc_tail
REALLOC_TAIL_DEBUG_APP := $(BUILD_DIR)/realloc_tail_debug
SYSTEM_FAILURE_APP := $(BUILD_DIR)/system_call_failures_release
SYSTEM_FAILURE_DEBUG_APP := $(BUILD_DIR)/system_call_failures_debug
PERFORMANCE_APP := $(BUILD_DIR)/performance_benchmark
BENCHMARK_APP := $(BUILD_DIR)/memory_benchmark

CPPFLAGS := -I$(INC_DIR)
CFLAGS := -Wall -Wextra -g -fPIC

.PHONY: all static_lib shared_lib test verify benchmark performance clean

all: static_lib test

static_lib: $(LIB)

$(LIB): $(OBJS) | $(LIB_DIR)
	$(AR) $(ARFLAGS) $@ $^

shared_lib: $(SHARED_LIB)

$(SHARED_LIB): $(OBJS) | $(LIB_DIR)
	$(CC) -pthread -shared -o $@ $^

test: $(TEST_APP)

verify: $(VERIFY_APP) $(COMPACT_TEST_APP) $(HEAP_INTEGRITY_APP) $(BLOCK_INDEX_APP) $(BLOCK_INDEX_LIFECYCLE_APP) $(INDEXED_LOOKUP_APP) $(PROTECTION_FAILURES_APP) $(ALLOCATION_STATE_APP) $(ALLOCATION_GUARD_APP) $(FREE_POISON_APP) $(THREAD_TEST_APP) $(THREAD_DEBUG_APP) $(REALLOC_GROWTH_APP) $(REALLOC_GROWTH_DEBUG_APP) $(REALLOC_SHRINK_APP) $(REALLOC_SHRINK_DEBUG_APP) $(REALLOC_TAIL_APP) $(REALLOC_TAIL_DEBUG_APP) $(SYSTEM_FAILURE_APP) $(SYSTEM_FAILURE_DEBUG_APP)
	./$(VERIFY_APP)
	./$(COMPACT_TEST_APP)
	./$(HEAP_INTEGRITY_APP)
	./$(BLOCK_INDEX_APP)
	./$(BLOCK_INDEX_LIFECYCLE_APP)
	./$(INDEXED_LOOKUP_APP)
	./$(PROTECTION_FAILURES_APP)
	./$(ALLOCATION_STATE_APP)
	./$(ALLOCATION_GUARD_APP)
	./$(FREE_POISON_APP)
	timeout 60s ./$(THREAD_TEST_APP)
	timeout 60s ./$(THREAD_DEBUG_APP)
	./$(REALLOC_GROWTH_APP)
	./$(REALLOC_GROWTH_DEBUG_APP)
	./$(REALLOC_SHRINK_APP)
	./$(REALLOC_SHRINK_DEBUG_APP)
	./$(REALLOC_TAIL_APP)
	./$(REALLOC_TAIL_DEBUG_APP)
	timeout 60s ./$(SYSTEM_FAILURE_APP)
	timeout 60s ./$(SYSTEM_FAILURE_DEBUG_APP)

benchmark: $(BENCHMARK_APP)
	./$(BENCHMARK_APP)

$(COMPACT_TEST_APP): verification/compact_metadata.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -std=c11 -O0 -UNDEBUG -o $@ verification/compact_metadata.c $(CORE_SRCS)

$(BENCHMARK_APP): verification/memory_benchmark.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/memory_benchmark.c $(CORE_SRCS)

$(VERIFY_APP): verification/break_patterns.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -std=c11 -O0 -o $@ verification/break_patterns.c $(CORE_SRCS)

$(TEST_APP): $(OBJS) $(wildcard $(TEST_DIR)/*.c) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -o $@ $(wildcard $(TEST_DIR)/*.c) $(OBJS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR) $(DEP_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -MMD -MP -MF $(DEP_DIR)/$*.d -c $< -o $@

$(BUILD_DIR) $(OBJ_DIR) $(DEP_DIR) $(LIB_DIR):
	mkdir -p $@

-include $(DEPS)

clean:
	rm -rf $(BUILD_DIR)
$(HEAP_INTEGRITY_APP): verification/heap_integrity.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/heap_integrity.c $(CORE_SRCS)

$(BLOCK_INDEX_APP): verification/block_index.c $(SRC_DIR)/blockIndex.c $(wildcard $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/block_index.c $(SRC_DIR)/blockIndex.c

$(BLOCK_INDEX_LIFECYCLE_APP): verification/block_index_lifecycle.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/block_index_lifecycle.c $(CORE_SRCS)

performance: $(PERFORMANCE_APP)
	./$(PERFORMANCE_APP)

$(INDEXED_LOOKUP_APP): verification/indexed_lookup.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/indexed_lookup.c $(CORE_SRCS)

$(PROTECTION_FAILURES_APP): verification/protection_failures.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/protection_failures.c $(CORE_SRCS)

$(PERFORMANCE_APP): verification/performance_benchmark.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/performance_benchmark.c $(CORE_SRCS)

$(ALLOCATION_STATE_APP): verification/allocation_state.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/allocation_state.c $(CORE_SRCS)

$(ALLOCATION_GUARD_APP): verification/allocation_guard.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -DHMM_ENABLE_CANARIES=1 -o $@ verification/allocation_guard.c $(CORE_SRCS)

$(FREE_POISON_APP): verification/free_poison.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -I$(SRC_DIR) -std=c11 -O2 -Werror -UNDEBUG -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ verification/free_poison.c $(CORE_SRCS)

# Independent allocator build profiles.
.PHONY: release debug

release:
	$(MAKE) BUILD_DIR=build/release CPPFLAGS="$(CPPFLAGS) -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0" CFLAGS="$(CFLAGS) -O2" static_lib shared_lib

debug:
	$(MAKE) BUILD_DIR=build/debug CPPFLAGS="$(CPPFLAGS) -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1" CFLAGS="$(CFLAGS) -O0 -g3" static_lib shared_lib

$(THREAD_TEST_APP): verification/thread_safety.c $(SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -fno-builtin -o $@ verification/thread_safety.c $(SRCS)

$(THREAD_DEBUG_APP): verification/thread_safety.c $(SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O0 -Werror -UNDEBUG -fno-builtin -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ verification/thread_safety.c $(SRCS)

# Verify allocator replacement through actual ELF interposition.
.PHONY: verify-libc

LIBC_VERIFY_APPS := $(BUILD_DIR)/libc_compatibility \
                    $(BUILD_DIR)/aligned_allocation \
                    $(BUILD_DIR)/extended_libc

$(LIBC_VERIFY_APPS): $(BUILD_DIR)/%: verification/%.c | $(BUILD_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -UNDEBUG -fno-builtin $< -ldl -o $@

verify-libc: release debug $(LIBC_VERIFY_APPS)
	@set -e; \
	ulimit -c 0; \
	for profile in release debug; do \
	    echo "========== LIBC: $$profile =========="; \
	    for app in $(LIBC_VERIFY_APPS); do \
	        timeout 30s env LD_PRELOAD="$(CURDIR)/build/$$profile/lib/libhmm.so" ./$$app; \
	    done; \
	done

$(REALLOC_GROWTH_APP): verification/realloc_growth.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/realloc_growth.c $(CORE_SRCS)

$(REALLOC_GROWTH_DEBUG_APP): verification/realloc_growth.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ verification/realloc_growth.c $(CORE_SRCS)

$(REALLOC_SHRINK_APP): verification/realloc_shrink.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/realloc_shrink.c $(CORE_SRCS)

$(REALLOC_SHRINK_DEBUG_APP): verification/realloc_shrink.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ verification/realloc_shrink.c $(CORE_SRCS)

$(REALLOC_TAIL_APP): verification/realloc_tail.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -o $@ verification/realloc_tail.c $(CORE_SRCS)

$(REALLOC_TAIL_DEBUG_APP): verification/realloc_tail.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ verification/realloc_tail.c $(CORE_SRCS)

$(SYSTEM_FAILURE_APP): verification/system_call_failures.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O2 -Werror -UNDEBUG -o $@ $< $(CORE_SRCS) -Wl,--wrap=sbrk -Wl,--wrap=mmap

$(SYSTEM_FAILURE_DEBUG_APP): verification/system_call_failures.c $(CORE_SRCS) $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -Isrc -std=c11 -O0 -Werror -UNDEBUG -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ $< $(CORE_SRCS) -Wl,--wrap=sbrk -Wl,--wrap=mmap

# Extended randomized correctness verification.
.PHONY: verify-stress verify-ubsan

STRESS_DEPS := verification/randomized_stress.c \
               $(CORE_SRCS) \
               $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h)

STRESS_FLAGS := -Isrc -std=c11 -Werror -UNDEBUG

UBSAN_FLAGS := -O1 -g3 -fno-omit-frame-pointer \
               -fsanitize=undefined \
               -fno-sanitize-recover=all

$(BUILD_DIR)/randomized_stress_release: $(STRESS_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(STRESS_FLAGS) -O2 -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0 -o $@ $< $(CORE_SRCS)

$(BUILD_DIR)/randomized_stress_debug: $(STRESS_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(STRESS_FLAGS) -O0 -g3 -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ $< $(CORE_SRCS)

$(BUILD_DIR)/randomized_ubsan_release: $(STRESS_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(STRESS_FLAGS) $(UBSAN_FLAGS) -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0 -o $@ $< $(CORE_SRCS)

$(BUILD_DIR)/randomized_ubsan_debug: $(STRESS_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(STRESS_FLAGS) $(UBSAN_FLAGS) -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ $< $(CORE_SRCS)

verify-stress: $(BUILD_DIR)/randomized_stress_release $(BUILD_DIR)/randomized_stress_debug
	timeout 180s ./$(BUILD_DIR)/randomized_stress_release
	timeout 180s ./$(BUILD_DIR)/randomized_stress_debug

verify-ubsan: $(BUILD_DIR)/randomized_ubsan_release $(BUILD_DIR)/randomized_ubsan_debug
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 timeout 180s ./$(BUILD_DIR)/randomized_ubsan_release
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 timeout 180s ./$(BUILD_DIR)/randomized_ubsan_debug

# Extended concurrent allocator verification.
.PHONY: verify-concurrent

CONCURRENT_DEPS := verification/concurrent_stress.c \
                   $(SRCS) \
                   $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h)

CONCURRENT_FLAGS := -Isrc -std=c11 -Werror -UNDEBUG -fno-builtin

$(BUILD_DIR)/concurrent_stress_release: $(CONCURRENT_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(CONCURRENT_FLAGS) -O2 -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0 -o $@ $< $(SRCS)

$(BUILD_DIR)/concurrent_stress_debug: $(CONCURRENT_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(CONCURRENT_FLAGS) -O0 -g3 -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ $< $(SRCS)

verify-concurrent: $(BUILD_DIR)/concurrent_stress_release $(BUILD_DIR)/concurrent_stress_debug
	timeout 180s ./$(BUILD_DIR)/concurrent_stress_release
	timeout 180s ./$(BUILD_DIR)/concurrent_stress_debug

# ThreadSanitizer verification of the core allocator.
.PHONY: verify-tsan

TSAN_DEPS := verification/concurrent_stress.c \
             $(CORE_SRCS) \
             $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.h)

TSAN_FLAGS := -Isrc -std=c11 -Werror -UNDEBUG \
              -O1 -g3 -fno-builtin \
              -fno-omit-frame-pointer \
              -fsanitize=thread -fPIE -pie \
              -DHMM_TEST_CORE_ONLY

$(BUILD_DIR)/concurrent_tsan_release: $(TSAN_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(TSAN_FLAGS) -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0 -o $@ $< $(CORE_SRCS)

$(BUILD_DIR)/concurrent_tsan_debug: $(TSAN_DEPS) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) $(TSAN_FLAGS) -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1 -o $@ $< $(CORE_SRCS)

verify-tsan: $(BUILD_DIR)/concurrent_tsan_release $(BUILD_DIR)/concurrent_tsan_debug
	TSAN_OPTIONS=halt_on_error=1 timeout 180s ./$(BUILD_DIR)/concurrent_tsan_release
	TSAN_OPTIONS=halt_on_error=1 timeout 180s ./$(BUILD_DIR)/concurrent_tsan_debug

# Real-world application compatibility verification.
.PHONY: verify-applications

verify-applications: release debug
	python3 verification/application_compatibility.py
