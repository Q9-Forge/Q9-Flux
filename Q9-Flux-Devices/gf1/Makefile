CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror -Isrc

BUILD   := build
OBJS    := $(BUILD)/gf1.o
TEST1   := $(BUILD)/test_gf1

.PHONY: all test clean

all: $(OBJS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/gf1.o: src/gf1.c src/gf1.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@


$(TEST1): tests/test_gf1.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

test: $(TEST1)
	./$(TEST1)

clean:
	rm -rf $(BUILD)
