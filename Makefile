# Makefile - CMake wrapper
# App name extracted from the first add_executable() call in CMakeLists.txt.
# Usage:
#   make          -> debug build
#   make release  -> release build
#   make test     -> debug build + run tests
#   make clean    -> remove all build directories and symlink

APP_NAME := amaze

BUILD_DIR_DEBUG   := build/Debug
BUILD_DIR_RELEASE := build/Release

MAKEFLAGS += --no-print-directory

CMAKE       := cmake
CMAKE_FLAGS :=
# On Windows, build with Ninja, so "make" must be run from a Visual Studio
# Developer prompt (which puts MSVC and Ninja on the PATH); pass Qt's and SDL3's
# locations with e.g. CMAKE_FLAGS='-DCMAKE_PREFIX_PATH=C:/Qt/6.8.0/msvc2022_64;C:/SDL3'
ifeq ($(OS),Windows_NT)
  GENERATOR := -G Ninja
endif
JOBS        := $(shell nproc 2>/dev/null || sysctl -n hw.logicalcpu 2>/dev/null || echo 4)

.PHONY: all debug release test clean

# ---------------------------------------------------------------------------
# Default target -> debug
# ---------------------------------------------------------------------------
all: debug

# ---------------------------------------------------------------------------
# Debug build
# ---------------------------------------------------------------------------
debug: $(BUILD_DIR_DEBUG)/CMakeCache.txt
	$(CMAKE) --build $(BUILD_DIR_DEBUG) --parallel $(JOBS)

$(BUILD_DIR_DEBUG)/CMakeCache.txt:
	@mkdir -p $(BUILD_DIR_DEBUG)
	$(CMAKE) $(GENERATOR) -S . -B $(BUILD_DIR_DEBUG) -DCMAKE_EXPORT_COMPILE_COMMANDS=1 -DCMAKE_BUILD_TYPE=Debug $(CMAKE_FLAGS)

# ---------------------------------------------------------------------------
# Release build
# ---------------------------------------------------------------------------
release: $(BUILD_DIR_RELEASE)/CMakeCache.txt
	$(CMAKE) --build $(BUILD_DIR_RELEASE) --parallel $(JOBS)

$(BUILD_DIR_RELEASE)/CMakeCache.txt:
	@mkdir -p $(BUILD_DIR_RELEASE)
	$(CMAKE) $(GENERATOR) -S . -B $(BUILD_DIR_RELEASE) -DCMAKE_EXPORT_COMPILE_COMMANDS=1 -DCMAKE_BUILD_TYPE=Release $(CMAKE_FLAGS)

# ---------------------------------------------------------------------------
# Test (debug build + run)
# ---------------------------------------------------------------------------
test: $(BUILD_DIR_DEBUG)/CMakeCache.txt
	$(CMAKE) --build $(BUILD_DIR_DEBUG) --target $(APP_NAME)_tests --parallel $(JOBS)
	@$(BUILD_DIR_DEBUG)/$(APP_NAME)_tests --reporter console

# ---------------------------------------------------------------------------
# Clean
# ---------------------------------------------------------------------------
clean:
	@rm -rf build $(APP_NAME)
	@echo "-> build directories removed"


