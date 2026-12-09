CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic -Werror
CPPFLAGS += -Iinclude
SRCS    := $(wildcard src/*.c)
OBJS    := $(SRCS:src/%.c=build/%.o)

RV_CC   ?= riscv64-linux-gnu-gcc
QEMU    ?= qemu-riscv64

.PHONY: all test fuzz sanitize examples clean

all: minicc

minicc: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

build/%.o: src/%.c include/minicc.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

# Build with AddressSanitizer + UBSan and run the whole suite.
sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="-std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer" minicc
	ASAN_OPTIONS=detect_leaks=0 python3 tests/run_tests.py

test: minicc
	python3 tests/run_tests.py

fuzz: minicc
	python3 tests/fuzz.py --count 300

# Compile and run one program:  make run FILE=examples/fib.mc
run: minicc
	./scripts/mcrun $(FILE)

clean:
	rm -rf build minicc out
