CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror -Isrc
# minimp3 is third-party code: same standard, warnings off
TPFLAGS ?= -std=c99 -O2 -w

BUILD   := build
OBJS    := $(BUILD)/vs1053.o $(BUILD)/flacdec.o $(BUILD)/minimp3_impl.o
TEST1   := $(BUILD)/test_vs1053

.PHONY: all test clean

all: $(OBJS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/vs1053.o: src/vs1053.c src/vs1053.h src/flacdec.h third_party/minimp3/minimp3.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/flacdec.o: src/flacdec.c src/flacdec.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/minimp3_impl.o: src/minimp3_impl.c third_party/minimp3/minimp3.h | $(BUILD)
	$(CC) $(TPFLAGS) -c $< -o $@

$(TEST1): tests/test_vs1053.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

test: $(TEST1)
	./$(TEST1)

clean:
	rm -rf $(BUILD)
