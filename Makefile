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

# --- optional SDL3 backend ----------------------------------------------------
# Detected, never required: if pkg-config can find SDL3, the SDL backend is
# compiled in (and ABSURD_HAS_SDL defined so platform.cpp wires it up);
# otherwise this block is inert and the build is exactly the zero-dependency
# build described in the README. Opt in at runtime with --sdl.
HAS_SDL := $(shell pkg-config --exists sdl3 2>/dev/null && echo yes)
ifeq ($(HAS_SDL),yes)
  CXXFLAGS   += -DABSURD_HAS_SDL $(shell pkg-config --cflags sdl3)
  LDFLAGS    += $(shell pkg-config --libs sdl3)
  ENGINE_CPP += engine/platform/platform_sdl.cpp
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

# Make tracks file timestamps, not flag changes — so installing (or removing)
# SDL between builds would otherwise leave stale objects compiled with the
# old ABSURD_HAS_SDL setting (found the hard way: platform.o kept its no-SDL
# factory after SDL was installed). Record the detection result in a stamp
# file every object depends on; when the result flips, everything rebuilds.
SDL_STAMP := $(BUILD)/.sdl-$(if $(HAS_SDL),on,off)
$(SDL_STAMP):
	@mkdir -p $(BUILD)
	@rm -f $(BUILD)/.sdl-on $(BUILD)/.sdl-off
	@touch $@
$(ENGINE_OBJ): $(SDL_STAMP)
