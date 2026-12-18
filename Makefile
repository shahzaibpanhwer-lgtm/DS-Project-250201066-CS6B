# ChessTrie - build
#
#   make test           build and run the unit tests
#   make replay_check   build the dataset replay tool
#   make clean          remove build/
#
# The main ./build/chesstrie program is added once the three index
# structures exist.

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
BUILD    := build

CORE_SRC := src/board.cpp
CORE_OBJ := $(CORE_SRC:src/%.cpp=$(BUILD)/%.o)

.PHONY: all test replay_check clean

all: $(BUILD)/test_board $(BUILD)/replay_check

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.cpp src/*.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/test_board: tests/test_board.cpp $(CORE_OBJ) | $(BUILD)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/replay_check: tests/replay_check.cpp $(CORE_OBJ) | $(BUILD)
	$(CXX) $(CXXFLAGS) $^ -o $@

test: $(BUILD)/test_board
	./$(BUILD)/test_board

replay_check: $(BUILD)/replay_check

clean:
	rm -rf $(BUILD)
