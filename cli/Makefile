CXX      ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -I../common
TARGET   := rogctl

all: $(TARGET)

$(TARGET): src/main.cpp ../common/ipc_protocol.h
	$(CXX) $(CXXFLAGS) -o $@ src/main.cpp

clean:
	rm -f $(TARGET)

.PHONY: all clean
