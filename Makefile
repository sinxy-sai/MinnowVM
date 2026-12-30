CXXFLAGS ?= -O3 -g
CXXFLAGS += -std=c++20 -Wall -Wextra -Wpedantic
CORE = src/x86.cpp src/control.cpp src/cpu.cpp src/board.cpp src/fdt.cpp
HEADERS = $(wildcard src/*.hpp)
.PHONY: all test clean
all: build/minnowvm build/harbor.bin

build:
	mkdir -p $@
build/minnowvm: src/main.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -Isrc $< $(CORE) -o $@
build/tests: tests/test.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -Isrc $< $(CORE) -o $@
build/mkharbor: examples/harbor.cpp | build
	$(CXX) $(CXXFLAGS) $< -o $@
build/harbor.bin: build/mkharbor
	$< >$@
build/control-test: tests/control.cpp | build
	$(CXX) $(CXXFLAGS) $< -o $@
test: all build/tests build/control-test build/x86-test
	build/tests
	timeout 15 build/control-test
	build/x86-test
	truncate -s 0 build/test.raw && truncate -s 1M build/test.raw
	printf "+!" | build/minnowvm --kernel build/harbor.bin --data-disk build/test.raw | grep -q "volume=1"
	printf "?!" | build/minnowvm --kernel build/harbor.bin --data-disk build/test.raw | grep -q "volume=1"
	printf 'echo!\n' | build/minnowvm --kernel build/harbor.bin --max-steps 200000 | grep -q echo
clean:
	$(RM) -r build

build/x86-test: tests/x86.cpp src/x86.cpp $(HEADERS) | build
	$(CXX) $(CXXFLAGS) -Isrc tests/x86.cpp src/x86.cpp -o $@
