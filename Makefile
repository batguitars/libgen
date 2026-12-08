# libgen - host tests and a cross-compile check
#
#   make test   build and run the host tests (ASan + UBSan)
#   make arm    compile the library for Cortex-M4 (STM32F4) as a check
#   make bench  worst-case playback benchmark (host, -O2)
#   make clean

CC       ?= cc
ARM_CC   ?= arm-none-eabi-gcc
CFLAGS   ?= -O1 -g
WARN      = -std=c99 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror
SAN       = -fsanitize=address,undefined -fno-omit-frame-pointer
SRC       = src/gen.c
BUILD     = build

.PHONY: all test arm bench clean

all: test arm

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/test_gen: $(SRC) tests/test_main.c include/gen.h | $(BUILD)
	$(CC) $(CFLAGS) $(WARN) $(SAN) -Iinclude $(SRC) tests/test_main.c -o $@

test: $(BUILD)/test_gen
	./$(BUILD)/test_gen

bench: | $(BUILD)
	$(CC) -O2 -std=c99 -Wall -Wextra -Werror -Iinclude $(SRC) tests/bench.c -o $(BUILD)/bench
	./$(BUILD)/bench

arm: | $(BUILD)
	$(ARM_CC) -mcpu=cortex-m4 -mthumb -Os $(WARN) -Iinclude -c $(SRC) -o $(BUILD)/gen_arm.o
	arm-none-eabi-size $(BUILD)/gen_arm.o

clean:
	rm -rf $(BUILD)
