CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror -Isrc

BUILD   := build
OBJS    := $(BUILD)/i82786.o $(BUILD)/i82786_dp.o $(BUILD)/i82786_gp.o
TEST1   := $(BUILD)/test_i82786_stage1
TEST2   := $(BUILD)/test_i82786_stage2
TEST3   := $(BUILD)/test_i82786_stage3
TEST4   := $(BUILD)/test_i82786_stage4
TEST5   := $(BUILD)/test_i82786_v33_compat

.PHONY: all test clean

all: $(OBJS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/i82786.o: src/i82786.c src/i82786.h src/i82786_regs.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/i82786_dp.o: src/i82786_dp.c src/i82786.h src/i82786_regs.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/i82786_gp.o: src/i82786_gp.c src/i82786.h src/i82786_regs.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(TEST1): tests/test_i82786_stage1.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(TEST2): tests/test_i82786_stage2.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(TEST3): tests/test_i82786_stage3.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(TEST4): tests/test_i82786_stage4.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(TEST5): tests/test_i82786_v33_compat.c $(OBJS) | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

test: $(TEST1) $(TEST2) $(TEST3) $(TEST4) $(TEST5)
	./$(TEST1)
	./$(TEST2)
	./$(TEST3)
	./$(TEST4)
	./$(TEST5)

clean:
	rm -rf $(BUILD)
