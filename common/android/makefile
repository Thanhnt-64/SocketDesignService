CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O0 -Iinc
LDFLAGS = -lpthread

SRCS = src/Handler.cpp src/Looper.cpp src/MessageQueue.cpp test/main.cpp
TARGET = test/looper_demo

.PHONY: all run clean

all: $(TARGET)

$(TARGET): $(SRCS)
	@echo "Building $(TARGET)..."
	@$(CXX) $(CXXFLAGS) -o $@ $(SRCS) $(LDFLAGS)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)
