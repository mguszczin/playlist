CXX = g++
CXXFLAGS = -Wall -Wextra -std=c++23 -O2 -I.
TEST_DIR = tests

SOURCES := $(wildcard *.cpp)
TARGETS := $(SOURCES:.cpp=)

TEST_SOURCES := $(wildcard $(TEST_DIR)/*.cpp)
TEST_TARGETS := $(TEST_SOURCES:.cpp=)

.PHONY: all clean test

all: $(TARGETS)

%: %.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

$(TEST_DIR)/%: $(TEST_DIR)/%.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

test: $(TEST_TARGETS)

clean:
	rm -f $(TARGETS) $(TEST_TARGETS)