CXX ?= g++
CPPFLAGS += -Iframework/runtime/include
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O0
LDLIBS += -pthread
ASIO_INCLUDE ?= /usr/include

RUNTIME_SRCS := $(wildcard framework/runtime/src/*.cpp)
RUNTIME_HEADERS := $(wildcard framework/runtime/include/*.h)
BUILD_DIR := build

.PHONY: all runtime driver test clean
all: runtime driver
runtime: $(BUILD_DIR)/looper_demo $(BUILD_DIR)/looper_v1_test
driver: $(BUILD_DIR)/driver_demo

$(BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/looper_demo: $(RUNTIME_SRCS) examples/looper/main.cpp $(RUNTIME_HEADERS) Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(RUNTIME_SRCS) examples/looper/main.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/looper_v1_test: $(RUNTIME_SRCS) tests/runtime/looper_v1_test.cpp $(RUNTIME_HEADERS) Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(RUNTIME_SRCS) tests/runtime/looper_v1_test.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/driver_demo: driver/src/Driver.cpp driver/include/Driver.h examples/driver_demo/main.cpp Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) -Idriver/include -I$(ASIO_INCLUDE) $(CXXFLAGS) driver/src/Driver.cpp examples/driver_demo/main.cpp $(LDFLAGS) $(LDLIBS) -o $@

test: runtime
	timeout 10 ./$(BUILD_DIR)/looper_v1_test
	timeout 10 ./$(BUILD_DIR)/looper_demo

clean:
	rm -rf $(BUILD_DIR)
