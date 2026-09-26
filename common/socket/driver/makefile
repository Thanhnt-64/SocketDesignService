CXX = g++
CXXFLAGS = -std=c++17 -Wall -O2 -I"/home/thanh/UDS/common/asio/include"
LDFLAGS = -lpthread

SRCS = Driver.cpp main.cpp
OBJS = $(SRCS:.cpp=.o)
TARGET = driver_test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)
