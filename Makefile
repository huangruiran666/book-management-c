CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2 -Iinclude -pthread
LDFLAGS ?= -pthread

BUILD_DIR := build
LIB_SRCS := $(wildcard src/*.c)
LIB_SRCS := $(filter-out src/main.c,$(LIB_SRCS))
LIB_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/obj/%.o,$(LIB_SRCS))
LIB := $(BUILD_DIR)/libbookstore.a

.PHONY: all test clean asan bench gen

all: $(BUILD_DIR)/bookctl $(BUILD_DIR)/gen_books $(BUILD_DIR)/bench

$(BUILD_DIR)/obj/%.o: src/%.c
	@mkdir -p $(BUILD_DIR)/obj
	$(CC) $(CFLAGS) -c $< -o $@

$(LIB): $(LIB_OBJS)
	ar rcs $@ $^

$(BUILD_DIR)/bookctl: src/main.c $(LIB)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -L$(BUILD_DIR) -lbookstore $(LDFLAGS) -o $@

$(BUILD_DIR)/gen_books: tools/gen_books.c $(LIB)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -L$(BUILD_DIR) -lbookstore $(LDFLAGS) -o $@

$(BUILD_DIR)/bench: tools/bench.c $(LIB)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -L$(BUILD_DIR) -lbookstore $(LDFLAGS) -o $@

$(BUILD_DIR)/test_%: tests/test_%.c $(LIB)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -L$(BUILD_DIR) -lbookstore $(LDFLAGS) -o $@

test: $(BUILD_DIR)/test_arena $(BUILD_DIR)/test_hashtable $(BUILD_DIR)/test_bookstore
	$(BUILD_DIR)/test_arena
	$(BUILD_DIR)/test_hashtable
	$(BUILD_DIR)/test_bookstore

# 手动内存管理 + 大量指针操作的代码，光靠代码审查不够放心，
# 用 AddressSanitizer + UndefinedBehaviorSanitizer 把整套测试真跑一遍，
# 抓越界读写、use-after-free、内存泄漏、未定义行为。
asan: CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -O0 -g -Iinclude -pthread -fsanitize=address,undefined -fno-omit-frame-pointer
asan: LDFLAGS := -pthread -fsanitize=address,undefined
asan: clean test

gen: $(BUILD_DIR)/gen_books
	@mkdir -p data
	$(BUILD_DIR)/gen_books 1000000 data/books.db

bench: $(BUILD_DIR)/bench
	$(BUILD_DIR)/bench data/books.db

clean:
	rm -rf $(BUILD_DIR)
