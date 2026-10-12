CXX := g++
CPPFLAGS := -std=c++17 -Wall -O2 \
	-I. \
	-I./android/inc \
	-I./ServiceA \
	-I./ServiceB
LDFLAGS := -pthread -lboost_system

ANDROID_SRCS := $(wildcard android/src/*.cpp)
COMMON_SRCS := SSocket.cpp $(ANDROID_SRCS)
COMMON_OBJS := $(patsubst %.cpp,%.o,$(COMMON_SRCS))

SERVICE_A := ServiceA/service_a
SERVICE_B := ServiceB/service_b

.PHONY: all clean

all: libdraftdebug.a $(SERVICE_A) $(SERVICE_B)

libdraftdebug.a: $(COMMON_OBJS)
	ar rcs $@ $^

$(SERVICE_A): ServiceA/main.cpp libdraftdebug.a
	$(CXX) $(CPPFLAGS) -o $@ ServiceA/main.cpp libdraftdebug.a $(LDFLAGS)

$(SERVICE_B): ServiceB/main.cpp libdraftdebug.a
	$(CXX) $(CPPFLAGS) -o $@ ServiceB/main.cpp libdraftdebug.a $(LDFLAGS)

clean:
	rm -f $(COMMON_OBJS) libdraftdebug.a $(SERVICE_A) $(SERVICE_B)
