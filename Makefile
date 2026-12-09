CC ?= gcc
BASE := -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -Iinclude -g -MMD
MODE ?= asan
ifeq ($(MODE),asan)
SAN := -fsanitize=address,undefined -fno-omit-frame-pointer
else ifeq ($(MODE),tsan)
SAN := -fsanitize=thread
else
SAN :=
endif
# 基准要计真实延迟，用优化构建、不开 sanitizer
BENCH_MODE := plain
BENCH_CFLAGS := -D_POSIX_C_SOURCE=200809L -std=c11 -O2 -Wall -Wextra -Iinclude -MMD

CFLAGS := $(BASE) $(SAN)
LDFLAGS := $(SAN)

SRCS := $(wildcard src/*.c)
OBJS := $(SRCS:src/%.c=build/$(MODE)/%.o)
BENCH_OBJS := $(patsubst src/%.c,build/$(BENCH_MODE)/%.o,$(SRCS))
TESTS := $(patsubst tests/test_%.c,build/$(MODE)/test_%,$(wildcard tests/test_*.c))
BENCHES := $(patsubst tests/bench_%.c,build/$(BENCH_MODE)/bench_%,$(wildcard tests/bench_*.c))

all: $(TESTS)

bench: $(BENCHES)

build/$(MODE):
	mkdir -p build/$(MODE)

build/$(BENCH_MODE):
	mkdir -p build/$(BENCH_MODE)

build/$(MODE)/%.o: src/%.c | build/$(MODE)
	$(CC) $(CFLAGS) -c $< -o $@

build/$(BENCH_MODE)/%.o: src/%.c | build/$(BENCH_MODE)
	$(CC) $(BENCH_CFLAGS) -c $< -o $@

build/$(MODE)/test_%: tests/test_%.c $(OBJS) | build/$(MODE)
	$(CC) $(CFLAGS) $< $(OBJS) $(LDFLAGS) -lpthread -o $@

build/$(BENCH_MODE)/bench_%: tests/bench_%.c $(BENCH_OBJS) | build/$(BENCH_MODE)
	$(CC) $(BENCH_CFLAGS) $< $(BENCH_OBJS) -lpthread -o $@

# run 跑单元测试与断言式基准；基准是优化构建，不参与 sanitizer
run: all bench
	@for t in $(TESTS); do echo "== $$t"; ./$$t; echo "exit=$$?"; done
	@for b in $(BENCHES); do echo "== $$b"; ./$$b; echo "exit=$$?"; done

clean:
	rm -rf build

-include $(wildcard build/*/*.d)

.PHONY: all bench run clean
