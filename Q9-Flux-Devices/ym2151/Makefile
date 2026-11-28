CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror -Isrc

BUILD   := build
OBJS    := $(BUILD)/ym2151.o
TEST1   := $(BUILD)/test_ym2151

.PHONY: all test clean

all: $(OBJS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/ym2151.o: src/ym2151.c src/ym2151.h src/ym2151_tables.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(TEST1): tests/test_ym2151.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

test: $(TEST1)
	./$(TEST1)

clean:
	rm -rf $(BUILD)
