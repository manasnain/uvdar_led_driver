CXX      ?= g++
CXXFLAGS  = -std=c++20 -O2 -Wall -Wextra -pthread
LDFLAGS   = -lpthread

.PHONY: all clean

all: led_driver

led_driver: main.cpp led_driver.cpp led_driver.hpp
	$(CXX) $(CXXFLAGS) main.cpp led_driver.cpp -o $@ $(LDFLAGS)

clean:
	$(RM) led_driver
