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
OBJS := $(SRCS:$(SRC_DIR)/%.c=$(OBJ_DIR)/%.o)
DEPS := $(SRCS:$(SRC_DIR)/%.c=$(DEP_DIR)/%.d)
TEST_SRCS := $(wildcard $(TEST_DIR)/*.c)
LIB := $(LIB_DIR)/libhmm.a
SHARED_LIB := $(LIB_DIR)/libhmm.so
TEST_APP := $(BUILD_DIR)/hmm_test

CPPFLAGS := -I$(INC_DIR)
CFLAGS := -Wall -Wextra -g -fPIC

.PHONY: all static_lib shared_lib test release debug clean

all: static_lib $(TEST_APP)

static_lib: $(LIB)

$(LIB): $(OBJS) | $(LIB_DIR)
	$(AR) $(ARFLAGS) $@ $^

shared_lib: $(SHARED_LIB)

$(SHARED_LIB): $(OBJS) | $(LIB_DIR)
	$(CC) -pthread -shared -o $@ $^

test: $(TEST_APP)
	timeout 60s ./$(TEST_APP)

$(TEST_APP): $(OBJS) $(TEST_SRCS) $(wildcard $(INC_DIR)/*.h) | $(BUILD_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -UNDEBUG -fno-builtin -o $@ $(TEST_SRCS) $(OBJS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR) $(DEP_DIR)
	$(CC) -pthread $(CPPFLAGS) $(CFLAGS) -MMD -MP -MF $(DEP_DIR)/$*.d -c $< -o $@

$(BUILD_DIR) $(OBJ_DIR) $(DEP_DIR) $(LIB_DIR):
	mkdir -p $@

release:
	$(MAKE) BUILD_DIR=build/release CPPFLAGS="$(CPPFLAGS) -DHMM_ENABLE_CANARIES=0 -DHMM_ENABLE_POISON=0" CFLAGS="$(CFLAGS) -O2" static_lib shared_lib

debug:
	$(MAKE) BUILD_DIR=build/debug CPPFLAGS="$(CPPFLAGS) -DHMM_ENABLE_CANARIES=1 -DHMM_ENABLE_POISON=1" CFLAGS="$(CFLAGS) -O0 -g3" static_lib shared_lib

clean:
	rm -rf $(BUILD_DIR)

-include $(DEPS)
