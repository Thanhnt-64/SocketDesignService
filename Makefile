CXX ?= g++
AR ?= ar
ASIO_INCLUDE ?= $(if $(wildcard .deps/asio/usr/include/asio.hpp),.deps/asio/usr/include,/usr/include)
BUILD_DIR ?= build
LOG_DIR ?= logs
LOGVIEW_PORT ?= 8765
PYTHON ?= python3
CPPFLAGS += -DASIO_STANDALONE -Iframework/logging/include -I$(ASIO_INCLUDE) -Iframework/protocol/include -Iframework/transport/include -Iframework/rpc/include -Iframework/runtime/include -Idriver/include -Iframework/application/include
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O0 -g
LDLIBS += -pthread

LOGGING_SRCS := $(wildcard framework/logging/src/*.cpp)
LOGGING_LIB := $(BUILD_DIR)/liblogging.a
PROTOCOL_SRCS := $(wildcard framework/protocol/src/*.cpp)
TRANSPORT_SRCS := $(wildcard framework/transport/src/*.cpp)
RPC_SRCS := $(wildcard framework/rpc/src/*.cpp)
RUNTIME_SRCS := $(wildcard framework/runtime/src/*.cpp)
DRIVER_SRCS := driver/src/Driver.cpp
APP_SRCS := $(wildcard framework/application/src/*.cpp)
SERVICES := service_a service_b
service_a_APIS := service_a service_b
service_b_APIS := service_b service_a
api_libs = $(addprefix $(BUILD_DIR)/lib,$(addsuffix _api.a,$(1)))
obj = $(patsubst %.cpp,$(BUILD_DIR)/obj/%.o,$(1))
CORE := $(BUILD_DIR)/librpc.a $(BUILD_DIR)/libtransport.a $(BUILD_DIR)/libprotocol.a
FRAMEWORK := $(BUILD_DIR)/libbinder.a $(CORE) $(BUILD_DIR)/libruntime.a $(LOGGING_LIB)
ALL_LIBS := $(BUILD_DIR)/libdriver.a $(call api_libs,$(SERVICES)) $(FRAMEWORK)
PROGRAMS := driver $(SERVICES) looper_demo looper_v1_test transport_test protocol_test rpc_test driver_test logging_test
.PHONY: all libs driver services runtime transport protocol rpc test integration clean logview demo
logview:
	$(PYTHON) tools/logview.py serve "$(abspath $(LOG_DIR))" --port $(LOGVIEW_PORT)
demo:
	$(PYTHON) tools/demo.py --build-dir "$(abspath $(BUILD_DIR))" --log-dir "$(abspath $(LOG_DIR))" --port $(LOGVIEW_PORT)
all: libs $(addprefix $(BUILD_DIR)/,$(PROGRAMS))
libs: $(ALL_LIBS)
driver: $(BUILD_DIR)/driver
services: $(addprefix $(BUILD_DIR)/,$(SERVICES))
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
$(BUILD_DIR)/libbinder.a: $(call obj,$(APP_SRCS))
	$(AR) rcs $@ $^
# Only API headers cross service boundaries. Each executable owns its implementation.
define service_rules
$(BUILD_DIR)/obj/services/$(1)/api/%.o: CPPFLAGS += -Iservices/$(1)/api
$(BUILD_DIR)/obj/services/$(1)/src/%.o: CPPFLAGS += -Iservices/$(1)/include $(foreach api,$($(1)_APIS),-Iservices/$(api)/api)
$(BUILD_DIR)/lib$(1)_api.a: $(call obj,$(wildcard services/$(1)/api/*.cpp))
	$$(AR) rcs $$@ $$^
$(BUILD_DIR)/$(1): $(call obj,$(wildcard services/$(1)/src/*.cpp)) $(call api_libs,$($(1)_APIS)) $(FRAMEWORK)
endef
$(foreach service,$(SERVICES),$(eval $(call service_rules,$(service))))

$(BUILD_DIR)/obj/tests/driver/driver_test.o: CPPFLAGS += -Iservices/service_b/include -Iservices/service_b/api
$(BUILD_DIR)/driver: $(call obj,driver/src/main.cpp) $(BUILD_DIR)/libdriver.a $(CORE) $(LOGGING_LIB)
$(BUILD_DIR)/looper_demo: $(call obj,examples/looper/main.cpp) $(BUILD_DIR)/libruntime.a $(LOGGING_LIB)
$(BUILD_DIR)/looper_v1_test: $(call obj,tests/runtime/looper_v1_test.cpp) $(BUILD_DIR)/libruntime.a $(LOGGING_LIB)
$(BUILD_DIR)/transport_test: $(call obj,tests/transport/transport_test.cpp) $(CORE) $(LOGGING_LIB)
$(BUILD_DIR)/protocol_test: $(call obj,tests/protocol/protocol_test.cpp) $(BUILD_DIR)/libprotocol.a $(LOGGING_LIB)
$(BUILD_DIR)/rpc_test: $(call obj,tests/rpc/rpc_test.cpp) $(CORE) $(LOGGING_LIB)
$(BUILD_DIR)/driver_test: $(call obj,tests/driver/driver_test.cpp services/service_b/src/ServiceB.cpp) $(ALL_LIBS)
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
