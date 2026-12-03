CXX      ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -MMD -MP -I../common
LDFLAGS  ?= -ludev -lpthread

SRCS := \
	src/main.cpp \
	src/daemon_core.cpp \
	src/ipc_server.cpp \
	src/udev_monitor.cpp \
	src/config_store.cpp \
	src/aura_sync_hub.cpp \
	src/modules/clavis_hid_led.cpp \
	src/modules/clavis_audio_module.cpp \
	src/modules/chakram_x_hid.cpp \
	src/modules/chakram_x_module.cpp \
	src/modules/zephyrus_g14_module.cpp

OBJS := $(SRCS:.cpp=.o)
DEPS := $(SRCS:.cpp=.d)
TARGET := rogd

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(DEPS)

clean:
	rm -f $(OBJS) $(DEPS) $(TARGET)

.PHONY: all clean
