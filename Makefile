CXX ?= g++
CXXFLAGS = -std=c++20 -pthread -Wall -Wextra
BUILD_DIR = build

.PHONY: all clean

all:
	@echo "No build targets configured yet."

clean:
	rm -rf $(BUILD_DIR)
