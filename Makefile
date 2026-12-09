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

# ---------------------------------------------------------------------------
# Platform detection
# Directories are made and removed with `cmake -E`, not mkdir/rm, since on
# Windows make may run commands with cmd.exe rather than a POSIX shell.
# ---------------------------------------------------------------------------
ifeq ($(OS),Windows_NT)
	# Run make from a Visual Studio x64 Developer prompt, which puts MSVC and
	# Ninja on the PATH
	GENERATOR := -G Ninja
	JOBS      := $(NUMBER_OF_PROCESSORS)

	# Qt's CMake config is under the kit's folder, not the version's.
	# Override with `make QT_DIR=...`
	QT_DIR ?= C:/Qt/6.10.2/msvc2022_64
	CMAKE_FLAGS += -DCMAKE_PREFIX_PATH="$(QT_DIR)"

	# SDL3 and Catch2 come from vcpkg (see vcpkg.json), linked statically
	# with the DLL C runtime, as Qt uses, so there's no SDL3 DLL. Override
	# with `make VCPKG_DIR=...` (not VCPKG_ROOT, which a Developer prompt sets
	# to Visual Studio's own vcpkg)
	VCPKG_DIR ?= $(subst \,/,$(USERPROFILE))/src/vcpkg
	CMAKE_FLAGS += -DCMAKE_TOOLCHAIN_FILE="$(VCPKG_DIR)/scripts/buildsystems/vcpkg.cmake"
	CMAKE_FLAGS += -DVCPKG_TARGET_TRIPLET=x64-windows-static-md
else
	JOBS := $(shell nproc 2>/dev/null || sysctl -n hw.logicalcpu 2>/dev/null || echo 4)
endif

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
	@$(CMAKE) -E make_directory $(BUILD_DIR_DEBUG)
	$(CMAKE) $(GENERATOR) -S . -B $(BUILD_DIR_DEBUG) -DCMAKE_EXPORT_COMPILE_COMMANDS=1 -DCMAKE_BUILD_TYPE=Debug $(CMAKE_FLAGS)

# ---------------------------------------------------------------------------
# Release build
# ---------------------------------------------------------------------------
release: $(BUILD_DIR_RELEASE)/CMakeCache.txt
	$(CMAKE) --build $(BUILD_DIR_RELEASE) --parallel $(JOBS)

$(BUILD_DIR_RELEASE)/CMakeCache.txt:
	@$(CMAKE) -E make_directory $(BUILD_DIR_RELEASE)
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
	@$(CMAKE) -E rm -rf build $(APP_NAME)
	@echo "-> build directories removed"


