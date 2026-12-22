# kvirtio standalone build and host tests.
#
#   make                     build and run the host test
#   make lib                 build build/libkvirtio.a
#   make single-header       copy the public header to build/single-header
#   make check-freestanding  compile with -nostdinc and no libc
#   make check               host test + freestanding compile check
#   make clean

CC ?= cc
AR ?= ar
CFLAGS ?= -std=gnu11 -O2 -g
WARN ?= -Wall -Wextra -Werror
KTYPES_INCLUDE ?= ../ktypes/include
KD_INCLUDE ?= ../kd/include

BUILD_DIR ?= build
OBJ_DIR := $(BUILD_DIR)/obj
IMPL_OBJ := $(OBJ_DIR)/kpm/kvirtio_impl.o
TEST_OBJ := $(OBJ_DIR)/tests/test_kvirtio.o
FREESTANDING_OBJ := $(OBJ_DIR)/tests/freestanding.o
LIB := $(BUILD_DIR)/libkvirtio.a
TEST := $(BUILD_DIR)/kvirtio-test
SINGLE_HEADER := $(BUILD_DIR)/single-header/kvirtio.h
HEADER := include/kvirtio.h

CORE_CFLAGS := -ffreestanding -fno-builtin \
	-fno-tree-loop-distribute-patterns -fno-stack-protector -nostdinc

.PHONY: all lib test single-header check-freestanding check clean
.DEFAULT_GOAL := all

all: test

lib: $(LIB)

single-header: $(SINGLE_HEADER)

$(SINGLE_HEADER): $(HEADER)
	@mkdir -p $(dir $@)
	cp $(HEADER) $@

$(IMPL_OBJ): kpm/kvirtio_impl.c $(HEADER)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(CORE_CFLAGS) -Iinclude \
		-I$(KTYPES_INCLUDE) -I$(KD_INCLUDE) -MMD -MP -c $< -o $@

$(LIB): $(IMPL_OBJ)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

$(TEST_OBJ): tests/test_kvirtio.c $(HEADER)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) -Iinclude -I$(KTYPES_INCLUDE) -I$(KD_INCLUDE) \
		-MMD -MP -c $< -o $@

$(TEST): $(TEST_OBJ) $(IMPL_OBJ)
	$(CC) $(CFLAGS) $^ -o $@

test: $(TEST)
	./$(TEST)

$(FREESTANDING_OBJ): tests/freestanding.c $(HEADER)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(WARN) $(CORE_CFLAGS) -Iinclude \
		-I$(KTYPES_INCLUDE) -I$(KD_INCLUDE) -MMD -MP -c $< -o $@

check-freestanding: $(FREESTANDING_OBJ)

check: test check-freestanding

clean:
	rm -rf $(BUILD_DIR)

-include $(IMPL_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(FREESTANDING_OBJ:.o=.d)
