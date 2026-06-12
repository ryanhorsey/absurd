# Absurd Engine — Makefile
#
# Why plain make and not CMake? CMake isn't installed on the reference
# machine, and a project with ~15 source files doesn't need a build-system
# generator. This file is the entire build: engine sources -> static lib,
# demo + tests link against it.
#
# Targets:
#   make            — build everything (lib, demo, tests)
#   make run        — build and launch the demo in a window
#   make test       — build and run the unit tests
#   make shots      — headless demo run, dumps PNG screenshots to build/
#   make clean

CXX      := clang++
CXXFLAGS := -std=c++20 -Wall -Wextra -O2 -g
OBJCXXFLAGS := $(CXXFLAGS) -fobjc-arc
LDFLAGS  :=

UNAME := $(shell uname -s)
ifeq ($(UNAME),Darwin)
  LDFLAGS += -framework Cocoa -framework QuartzCore
endif

BUILD := build

ENGINE_CPP := \
  engine/core/log.cpp \
  engine/gfx/raster.cpp \
  engine/gfx/font.cpp \
  engine/gfx/image.cpp \
  engine/platform/platform.cpp \
  engine/platform/platform_headless.cpp \
  engine/engine.cpp

ENGINE_MM :=
ifeq ($(UNAME),Darwin)
  ENGINE_MM += engine/platform/platform_macos.mm
endif

ENGINE_OBJ := $(ENGINE_CPP:%.cpp=$(BUILD)/%.o) $(ENGINE_MM:%.mm=$(BUILD)/%.o)

LIB := $(BUILD)/libabsurd.a

.PHONY: all run test shots clean

all: $(LIB) $(BUILD)/asteroids $(BUILD)/tests

# --- engine library ----------------------------------------------------------
$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: %.mm
	@mkdir -p $(dir $@)
	$(CXX) $(OBJCXXFLAGS) -c $< -o $@

$(LIB): $(ENGINE_OBJ)
	ar rcs $@ $^

# --- demo game ---------------------------------------------------------------
$(BUILD)/asteroids: demo/asteroids.cpp $(LIB)
	$(CXX) $(CXXFLAGS) $< $(LIB) $(LDFLAGS) -o $@

# --- tests -------------------------------------------------------------------
$(BUILD)/tests: tests/tests.cpp $(LIB)
	$(CXX) $(CXXFLAGS) $< $(LIB) $(LDFLAGS) -o $@

run: $(BUILD)/asteroids
	$(BUILD)/asteroids

test: $(BUILD)/tests
	$(BUILD)/tests

shots: $(BUILD)/asteroids
	$(BUILD)/asteroids --headless --frames 300 --shot-every 60 --shot-dir $(BUILD)

clean:
	rm -rf $(BUILD)

# Header dependencies: with this few files, a full understanding beats
# auto-generated .d files — every object depends on all headers.
HEADERS := $(shell find engine -name '*.h')
$(ENGINE_OBJ): $(HEADERS)
