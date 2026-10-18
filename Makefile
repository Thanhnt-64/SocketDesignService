CXX ?= g++
CPPFLAGS += -Iframework/runtime/include -DASIO_STANDALONE
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O0
LDLIBS += -pthread
ASIO_INCLUDE ?= /usr/include
TRANSPORT_CPPFLAGS := -Iframework/transport/include -Iframework/protocol/include -I$(ASIO_INCLUDE)
TRANSPORT_SRCS := $(wildcard framework/transport/src/Tcp*.cpp)
PROTOCOL_SRCS := $(wildcard framework/protocol/src/*.cpp)
PROTOCOL_HEADERS := $(wildcard framework/protocol/include/*.h)
TRANSPORT_HEADERS := $(wildcard framework/transport/include/Tcp*.h) $(PROTOCOL_HEADERS)

RPC_SRCS := $(wildcard framework/rpc/src/*.cpp)
RPC_HEADERS := $(wildcard framework/rpc/include/*.h)

RUNTIME_SRCS := $(wildcard framework/runtime/src/*.cpp)
RUNTIME_HEADERS := $(wildcard framework/runtime/include/*.h)
BUILD_DIR := build

.PHONY: all runtime driver transport protocol rpc test clean
all: runtime driver transport protocol rpc
runtime: $(BUILD_DIR)/looper_demo $(BUILD_DIR)/looper_v1_test
driver: $(BUILD_DIR)/driver_demo
transport: $(BUILD_DIR)/transport_test
protocol: $(BUILD_DIR)/protocol_test
rpc: $(BUILD_DIR)/rpc_test

$(BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/looper_demo: $(RUNTIME_SRCS) examples/looper/main.cpp $(RUNTIME_HEADERS) Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(RUNTIME_SRCS) examples/looper/main.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/looper_v1_test: $(RUNTIME_SRCS) tests/runtime/looper_v1_test.cpp $(RUNTIME_HEADERS) Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(RUNTIME_SRCS) tests/runtime/looper_v1_test.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/driver_demo: driver/src/Driver.cpp driver/include/Driver.h examples/driver_demo/main.cpp Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) -Idriver/include -I$(ASIO_INCLUDE) $(CXXFLAGS) driver/src/Driver.cpp examples/driver_demo/main.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/transport_test: $(TRANSPORT_SRCS) $(PROTOCOL_SRCS) $(TRANSPORT_HEADERS) tests/transport/transport_test.cpp Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(TRANSPORT_CPPFLAGS) $(CXXFLAGS) $(TRANSPORT_SRCS) $(PROTOCOL_SRCS) tests/transport/transport_test.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/protocol_test: $(PROTOCOL_SRCS) $(PROTOCOL_HEADERS) tests/protocol/protocol_test.cpp Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) -Iframework/protocol/include $(CXXFLAGS) $(PROTOCOL_SRCS) tests/protocol/protocol_test.cpp $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/rpc_test: $(RPC_SRCS) $(RPC_HEADERS) $(TRANSPORT_SRCS) $(TRANSPORT_HEADERS) $(PROTOCOL_SRCS) tests/rpc/rpc_test.cpp Makefile | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(TRANSPORT_CPPFLAGS) -Iframework/rpc/include $(CXXFLAGS) $(RPC_SRCS) $(TRANSPORT_SRCS) $(PROTOCOL_SRCS) tests/rpc/rpc_test.cpp $(LDFLAGS) $(LDLIBS) -o $@

test: runtime transport protocol rpc
	timeout 10 ./$(BUILD_DIR)/looper_v1_test
	timeout 10 ./$(BUILD_DIR)/looper_demo
	timeout 30 ./$(BUILD_DIR)/transport_test
	timeout 10 ./$(BUILD_DIR)/protocol_test
	timeout 45 ./$(BUILD_DIR)/rpc_test

clean:
	rm -rf $(BUILD_DIR)
