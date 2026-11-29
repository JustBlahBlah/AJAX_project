CXX ?= g++
PKG_CONFIG ?= pkg-config

BASE_CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -O2 -Iinclude
GPIOD_CFLAGS := $(shell $(PKG_CONFIG) --cflags libgpiod 2>/dev/null)
GPIOD_LIBS := $(shell $(PKG_CONFIG) --libs libgpiod 2>/dev/null)

SRCS := \
	src/config.cpp \
	src/sensors.cpp \
	src/gpio_controller.cpp \
	src/csv_logger.cpp \
	src/hub_service.cpp

TARGET := env-sensor-hub
TEST_BIN := test-env-hub

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(SRCS) src/main.cpp
	$(CXX) $(BASE_CXXFLAGS) $(CXXFLAGS) $(GPIOD_CFLAGS) \
		-o $@ $(SRCS) src/main.cpp $(LDFLAGS) $(GPIOD_LIBS)

$(TEST_BIN): $(SRCS) tests/test_env_hub.cpp
	$(CXX) $(BASE_CXXFLAGS) -DENVHUB_NO_LIBGPIOD \
		-o $@ $(SRCS) tests/test_env_hub.cpp

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -f $(TARGET) $(TEST_BIN)
