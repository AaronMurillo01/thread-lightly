CXX ?= g++
CXXFLAGS = -std=c++20 -pthread -Wall -Wextra
INCLUDES = -Isrc/shared
OPT_FLAGS = -O2
TSAN_FLAGS = -fsanitize=thread -g -O1

BUILD_DIR = build
TSAN_DIR = $(BUILD_DIR)/tsan

SHARED_HEADERS = src/shared/employee.hpp src/shared/timesheet.hpp src/shared/shared_store.hpp
SHARED_SRC = src/shared/shared_store.cpp
SHARED_OBJ = $(BUILD_DIR)/shared_store.o

UNIT_TEST_BIN = $(BUILD_DIR)/test_shared_store
CONCURRENCY_TEST_BIN = $(BUILD_DIR)/test_concurrency
BENCH_BIN = $(BUILD_DIR)/bench_shared_store

TSAN_UNIT_BIN = $(TSAN_DIR)/test_shared_store
TSAN_CONCURRENCY_BIN = $(TSAN_DIR)/test_concurrency
TSAN_BENCH_BIN = $(TSAN_DIR)/bench_shared_store

.PHONY: all build test tsan bench clean

all: build

build: $(UNIT_TEST_BIN) $(CONCURRENCY_TEST_BIN) $(BENCH_BIN)

$(SHARED_OBJ): $(SHARED_SRC) $(SHARED_HEADERS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OPT_FLAGS) $(INCLUDES) -c $(SHARED_SRC) -o $@

$(UNIT_TEST_BIN): $(SHARED_OBJ) tests/test_shared_store.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OPT_FLAGS) $(INCLUDES) $(SHARED_OBJ) tests/test_shared_store.cpp -o $@

$(CONCURRENCY_TEST_BIN): $(SHARED_OBJ) tests/test_concurrency.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OPT_FLAGS) $(INCLUDES) $(SHARED_OBJ) tests/test_concurrency.cpp -o $@

$(BENCH_BIN): $(SHARED_OBJ) benchmarks/bench_shared_store.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OPT_FLAGS) $(INCLUDES) $(SHARED_OBJ) benchmarks/bench_shared_store.cpp -o $@

test: $(UNIT_TEST_BIN) $(CONCURRENCY_TEST_BIN)
	./$(UNIT_TEST_BIN)
	./$(CONCURRENCY_TEST_BIN)

$(TSAN_UNIT_BIN): $(SHARED_SRC) $(SHARED_HEADERS) tests/test_shared_store.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(TSAN_FLAGS) $(INCLUDES) $(SHARED_SRC) tests/test_shared_store.cpp -o $@

$(TSAN_CONCURRENCY_BIN): $(SHARED_SRC) $(SHARED_HEADERS) tests/test_concurrency.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(TSAN_FLAGS) $(INCLUDES) $(SHARED_SRC) tests/test_concurrency.cpp -o $@

$(TSAN_BENCH_BIN): $(SHARED_SRC) $(SHARED_HEADERS) benchmarks/bench_shared_store.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(TSAN_FLAGS) $(INCLUDES) $(SHARED_SRC) benchmarks/bench_shared_store.cpp -o $@

tsan: $(TSAN_UNIT_BIN) $(TSAN_CONCURRENCY_BIN) $(TSAN_BENCH_BIN)
	./$(TSAN_UNIT_BIN)
	./$(TSAN_CONCURRENCY_BIN)
	./$(TSAN_BENCH_BIN)

bench: $(BENCH_BIN)
	./$(BENCH_BIN)

clean:
	rm -rf $(BUILD_DIR)
