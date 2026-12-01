CXX ?= g++
AR ?= ar
ASIO_INCLUDE ?= /usr/include
BUILD_DIR ?= build
LOG_DIR ?= logs
LOGVIEW_PORT ?= 8765
PYTHON ?= python3
CPPFLAGS += -DASIO_STANDALONE -Iframework/logging/include -I$(ASIO_INCLUDE) -Iframework/protocol/include -Iframework/transport/include -Iframework/rpc/include -Iframework/runtime/include -Idriver/include -Iinterfaces/service_b/include -Iservices/service_b/include -Iexamples/support
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O0 -g
LDLIBS += -pthread

LOGGING_SRCS := $(wildcard framework/logging/src/*.cpp)
LOGGING_LIB := $(BUILD_DIR)/liblogging.a
PROTOCOL_SRCS := $(wildcard framework/protocol/src/*.cpp)
TRANSPORT_SRCS := $(wildcard framework/transport/src/*.cpp)
RPC_SRCS := $(wildcard framework/rpc/src/*.cpp)
RUNTIME_SRCS := $(wildcard framework/runtime/src/*.cpp)
DRIVER_SRCS := driver/src/Driver.cpp
DEMO_SRCS := interfaces/service_b/src/Service.cpp services/service_b/src/ServiceB.cpp
obj = $(patsubst %.cpp,$(BUILD_DIR)/obj/%.o,$(1))
CORE := $(BUILD_DIR)/librpc.a $(BUILD_DIR)/libtransport.a $(BUILD_DIR)/libprotocol.a
ALL_LIBS := $(BUILD_DIR)/libdemo.a $(BUILD_DIR)/libdriver.a $(CORE) $(BUILD_DIR)/libruntime.a $(LOGGING_LIB)
PROGRAMS := driver service_a service_b looper_demo looper_v1_test transport_test protocol_test rpc_test driver_test logging_test
.PHONY: all libs driver services runtime transport protocol rpc test integration clean logview demo
logview:
	$(PYTHON) tools/logview.py serve "$(abspath $(LOG_DIR))" --port $(LOGVIEW_PORT)
demo:
	$(PYTHON) tools/demo.py --build-dir "$(abspath $(BUILD_DIR))" --log-dir "$(abspath $(LOG_DIR))" --port $(LOGVIEW_PORT)
all: libs $(addprefix $(BUILD_DIR)/,$(PROGRAMS))
libs: $(ALL_LIBS)
driver: $(BUILD_DIR)/driver
services: $(BUILD_DIR)/service_a $(BUILD_DIR)/service_b
runtime: $(BUILD_DIR)/looper_demo $(BUILD_DIR)/looper_v1_test
transport: $(BUILD_DIR)/transport_test
protocol: $(BUILD_DIR)/protocol_test
rpc: $(BUILD_DIR)/rpc_test

$(BUILD_DIR)/obj/%.o: %.cpp Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/liblogging.a: $(call obj,$(LOGGING_SRCS))
	$(AR) rcs $@ $^
$(BUILD_DIR)/libprotocol.a: $(call obj,$(PROTOCOL_SRCS))
	$(AR) rcs $@ $^
$(BUILD_DIR)/libtransport.a: $(call obj,$(TRANSPORT_SRCS))
	$(AR) rcs $@ $^
$(BUILD_DIR)/librpc.a: $(call obj,$(RPC_SRCS))
	$(AR) rcs $@ $^
$(BUILD_DIR)/libruntime.a: $(call obj,$(RUNTIME_SRCS))
	$(AR) rcs $@ $^
$(BUILD_DIR)/libdriver.a: $(call obj,$(DRIVER_SRCS))
	$(AR) rcs $@ $^
$(BUILD_DIR)/libdemo.a: $(call obj,$(DEMO_SRCS))
	$(AR) rcs $@ $^

$(BUILD_DIR)/driver: $(call obj,driver/src/main.cpp) $(BUILD_DIR)/libdriver.a $(CORE) $(LOGGING_LIB)
$(BUILD_DIR)/service_a: $(call obj,services/service_a/src/main.cpp) $(ALL_LIBS)
$(BUILD_DIR)/service_b: $(call obj,services/service_b/src/main.cpp) $(ALL_LIBS)
$(BUILD_DIR)/looper_demo: $(call obj,examples/looper/main.cpp) $(BUILD_DIR)/libruntime.a $(LOGGING_LIB)
$(BUILD_DIR)/looper_v1_test: $(call obj,tests/runtime/looper_v1_test.cpp) $(BUILD_DIR)/libruntime.a $(LOGGING_LIB)
$(BUILD_DIR)/transport_test: $(call obj,tests/transport/transport_test.cpp) $(CORE) $(LOGGING_LIB)
$(BUILD_DIR)/protocol_test: $(call obj,tests/protocol/protocol_test.cpp) $(BUILD_DIR)/libprotocol.a $(LOGGING_LIB)
$(BUILD_DIR)/rpc_test: $(call obj,tests/rpc/rpc_test.cpp) $(CORE) $(LOGGING_LIB)
$(BUILD_DIR)/driver_test: $(call obj,tests/driver/driver_test.cpp) $(ALL_LIBS)
$(BUILD_DIR)/logging_test: $(call obj,tests/logging/logging_test.cpp tests/logging/metadata_source.cpp) $(LOGGING_LIB)
$(addprefix $(BUILD_DIR)/,$(PROGRAMS)):
	$(CXX) $(CXXFLAGS) $^ $(LDFLAGS) $(LDLIBS) -o $@

test: all
	timeout 10 $(BUILD_DIR)/looper_v1_test
	timeout 10 $(BUILD_DIR)/looper_demo
	timeout 30 $(BUILD_DIR)/transport_test
	timeout 10 $(BUILD_DIR)/protocol_test
	timeout 45 $(BUILD_DIR)/rpc_test
	timeout 45 $(BUILD_DIR)/driver_test
	python3 tests/integration/process_test.py $(BUILD_DIR)
	python3 tests/logging/check_logs.py $(BUILD_DIR)/logging_test
	timeout 30 python3 tests/logging/check_clear.py $(BUILD_DIR)/logging_test
	python3 -m unittest discover -s tests/tools -p 'test_*.py'
integration: driver services
	python3 tests/integration/process_test.py $(BUILD_DIR)
clean:
	rm -rf $(BUILD_DIR)

-include $(shell find $(BUILD_DIR)/obj -name '*.d' 2>/dev/null)
