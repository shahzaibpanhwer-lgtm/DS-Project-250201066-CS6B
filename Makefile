# ChessTrie - build
#
#   make                build everything into build/
#   make test           build and run all tests (unit tests, then the
#                       cross-check and replay check on the 2k sample)
#   make bench          run the full benchmark (needs data/processed/*.uci)
#   make web            build and start the browser interface (localhost:8080)
#   make demo           the explorer on the committed 2k-game sample (no download)
#   make clean          remove build/
#
# Works with g++ or clang++ on Linux and macOS, and on Windows inside the
# MSYS2 UCRT64 terminal (see README, section 4).

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
BUILD    := build

# On Windows: peak-memory reading needs the process-status library, and the
# web interface needs Winsock.
ifeq ($(OS),Windows_NT)
LDLIBS   += -lpsapi -lws2_32
endif

CORE_SRC := src/board.cpp src/game.cpp src/array_index.cpp src/trie_index.cpp src/hash_index.cpp \
            src/export.cpp
CORE_OBJ := $(CORE_SRC:src/%.cpp=$(BUILD)/%.o)
HEADERS  := $(wildcard src/*.h)

PROGRAMS := $(BUILD)/chesstrie $(BUILD)/bench
TESTS    := $(BUILD)/test_board $(BUILD)/test_index $(BUILD)/test_edge_cases \
            $(BUILD)/test_export $(BUILD)/test_web \
            $(BUILD)/crosscheck $(BUILD)/replay_check

.PHONY: all test bench web demo clean

SAMPLE   := data/sample/games_2k.uci

all: $(PROGRAMS) $(TESTS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/chesstrie: src/main.cpp $(BUILD)/web_server.o $(CORE_OBJ) $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) src/main.cpp $(BUILD)/web_server.o $(CORE_OBJ) -o $@ $(LDLIBS)

$(BUILD)/bench: benchmarks/bench.cpp $(CORE_OBJ) $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) benchmarks/bench.cpp $(CORE_OBJ) -o $@ $(LDLIBS)

$(BUILD)/test_web: tests/test_web.cpp $(BUILD)/web_server.o $(CORE_OBJ) $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) $< $(BUILD)/web_server.o $(CORE_OBJ) -o $@ $(LDLIBS)

$(BUILD)/%: tests/%.cpp $(CORE_OBJ) $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) $< $(CORE_OBJ) -o $@ $(LDLIBS)

# Unit tests first (hand-worked answers), then the two whole-dataset checks
# on the committed sample: the three structures agree with each other and
# with brute force, and every game replays with no hash drift.
test: $(TESTS)
	./$(BUILD)/test_board
	./$(BUILD)/test_index
	./$(BUILD)/test_edge_cases
	./$(BUILD)/test_export
	./$(BUILD)/test_web
	./$(BUILD)/crosscheck $(SAMPLE) 2000 2000
	./$(BUILD)/replay_check $(SAMPLE)

bench: $(BUILD)/bench
	sh benchmarks/run_benchmarks.sh

web: $(BUILD)/chesstrie
	./$(BUILD)/chesstrie --web

demo: $(BUILD)/chesstrie
	./$(BUILD)/chesstrie --data $(SAMPLE)

clean:
	rm -rf $(BUILD)
