CXX ?= g++
ASIO_INCLUDE ?= $(if $(wildcard .deps/asio/usr/include/asio.hpp),.deps/asio/usr/include,/usr/include)
BUILD_DIR ?= build
LOG_DIR ?= logs
LOGVIEW_PORT ?= 8765
PYTHON ?= python3
CPPFLAGS += -DASIO_STANDALONE -Iframework/logging/include -I$(ASIO_INCLUDE) -Iframework/protocol/include -Iframework/transport/include -Iframework/rpc/include -Iframework/runtime/include -Idriver/include -Iframework/application/include
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O0 -g
LDLIBS += -pthread

LOGGING_SRCS := $(wildcard framework/logging/src/*.cpp)
PROTOCOL_SRCS := $(wildcard framework/protocol/src/*.cpp)
TRANSPORT_SRCS := $(wildcard framework/transport/src/*.cpp)
RPC_SRCS := $(wildcard framework/rpc/src/*.cpp)
RUNTIME_SRCS := $(wildcard framework/runtime/src/*.cpp)
DRIVER_SRCS := driver/src/Driver.cpp
APP_SRCS := $(wildcard framework/application/src/*.cpp)
SERVICES := service_a service_b
service_a_APIS := service_a service_b
service_b_APIS := service_b service_a
obj = $(patsubst %.cpp,$(BUILD_DIR)/obj/%.o,$(1))
api_objects = $(call obj,$(foreach api,$(1),$(wildcard services/$(api)/api/*.cpp)))
LOGGING := $(call obj,$(LOGGING_SRCS))
RUNTIME := $(call obj,$(RUNTIME_SRCS))
PROTOCOL := $(call obj,$(PROTOCOL_SRCS))
CORE := $(call obj,$(RPC_SRCS) $(TRANSPORT_SRCS)) $(PROTOCOL)
FRAMEWORK := $(call obj,$(APP_SRCS)) $(CORE) $(RUNTIME) $(LOGGING)
DRIVER := $(call obj,$(DRIVER_SRCS))
PROGRAMS := driver $(SERVICES) looper_demo looper_v1_test transport_test protocol_test rpc_test driver_test logging_test
.PHONY: all libs driver services runtime transport protocol rpc test integration clean logview demo
logview:
	$(PYTHON) tools/logview.py serve "$(abspath $(LOG_DIR))" --port $(LOGVIEW_PORT)
demo:
	$(PYTHON) tools/demo.py --build-dir "$(abspath $(BUILD_DIR))" --log-dir "$(abspath $(LOG_DIR))" --port $(LOGVIEW_PORT)
all: $(addprefix $(BUILD_DIR)/,$(PROGRAMS))
libs: $(FRAMEWORK) $(DRIVER) $(call api_objects,$(SERVICES))
driver: $(BUILD_DIR)/driver
services: $(addprefix $(BUILD_DIR)/,$(SERVICES))
runtime: $(BUILD_DIR)/looper_demo $(BUILD_DIR)/looper_v1_test
transport: $(BUILD_DIR)/transport_test
protocol: $(BUILD_DIR)/protocol_test
rpc: $(BUILD_DIR)/rpc_test

$(BUILD_DIR)/obj/%.o: %.cpp Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

# Only API headers cross service boundaries. Each executable owns its implementation.
define service_rules
$(BUILD_DIR)/obj/services/$(1)/api/%.o: CPPFLAGS += -Iservices/$(1)/api
$(BUILD_DIR)/obj/services/$(1)/src/%.o: CPPFLAGS += -Iservices/$(1)/include $(foreach api,$($(1)_APIS),-Iservices/$(api)/api)
$(BUILD_DIR)/$(1): $(call obj,$(wildcard services/$(1)/src/*.cpp)) $(call api_objects,$($(1)_APIS)) $(FRAMEWORK)
endef
$(foreach service,$(SERVICES),$(eval $(call service_rules,$(service))))

$(BUILD_DIR)/obj/tests/driver/driver_test.o: CPPFLAGS += -Iservices/service_b/include -Iservices/service_b/api
$(BUILD_DIR)/driver: $(call obj,driver/src/main.cpp) $(DRIVER) $(CORE) $(LOGGING)
$(BUILD_DIR)/looper_demo: $(call obj,examples/looper/main.cpp) $(RUNTIME) $(LOGGING)
$(BUILD_DIR)/looper_v1_test: $(call obj,tests/runtime/looper_v1_test.cpp) $(RUNTIME) $(LOGGING)
$(BUILD_DIR)/transport_test: $(call obj,tests/transport/transport_test.cpp) $(CORE) $(LOGGING)
$(BUILD_DIR)/protocol_test: $(call obj,tests/protocol/protocol_test.cpp) $(PROTOCOL) $(LOGGING)
$(BUILD_DIR)/rpc_test: $(call obj,tests/rpc/rpc_test.cpp) $(CORE) $(LOGGING)
$(BUILD_DIR)/driver_test: $(call obj,tests/driver/driver_test.cpp services/service_b/src/ServiceB.cpp) $(DRIVER) $(call api_objects,service_a service_b) $(FRAMEWORK)
$(BUILD_DIR)/logging_test: $(call obj,tests/logging/logging_test.cpp tests/logging/metadata_source.cpp) $(LOGGING)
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
