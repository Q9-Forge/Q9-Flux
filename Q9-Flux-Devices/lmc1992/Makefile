CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror -Isrc

BUILD   := build
OBJS    := $(BUILD)/lmc1992.o
TEST1   := $(BUILD)/test_lmc1992

.PHONY: all test clean

all: $(OBJS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/lmc1992.o: src/lmc1992.c src/lmc1992.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

# the test uses sin/log10 to make and measure signals; the core needs no libm
$(TEST1): tests/test_lmc1992.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -o $@

test: $(TEST1)
	./$(TEST1)

clean:
	rm -rf $(BUILD)
