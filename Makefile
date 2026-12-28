# ORION App Tester - Builds ps5test for Windows and Linux, from Linux or WSL.
# Copyright (C) 2026 BlackBearReloaded
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   make            build/linux/ps5test and, where Visual Studio is found, build/windows/ps5test.exe
#   make test       the tester's own tests on this system, with sanitizers
#   make test-windows   the same tests as a Windows program (from WSL)
#   make lint       format, static analysis, file headers
#   make format     put the code into its format
#   make package    what people download, in dist/
#
# `make test ONLY=script` runs the tests with "script" in their names, PARTS=1 all of them in
# one process.
#
# Windows programs are built here by clang with the headers and libraries of an
# installed Visual Studio and Windows SDK; no Windows compiler runs.

CXX := clang++
CC := clang
VERSION := 0.1.0

SOURCES := $(filter-out src/main.cpp,$(sort $(wildcard src/*/*.cpp src/*/*.c)))
TESTS := $(sort $(wildcard tests/unit/*.cpp))
WARNINGS := -Wall -Wextra -Wpedantic -Werror -fno-caret-diagnostics -ferror-limit=8
# The prefix map keeps the folder this is built in, and with it a person's name, out of the program.
COMMON := -Isrc -isystem third_party -DPS5TEST_VERSION=\"$(VERSION)\" -MMD -MP \
	-ffile-prefix-map=$(CURDIR)=.
CXXFLAGS := -std=c++20 $(WARNINGS) $(COMMON)
CFLAGS := -std=c11 -w $(COMMON)

# ---- Linux ----
LINUX := build/linux
LINUX_FLAGS := -O2 -g -pthread
LINUX_OBJECTS := $(SOURCES:%=$(LINUX)/%.o)
CHECKED := build/checked
CHECKED_FLAGS := -O1 -g -pthread -fsanitize=address,undefined -fno-sanitize-recover=undefined
# The only C here is stb. Its JPEG writer shifts bits out of an int and wants them gone.
CHECKED_C_FLAGS := $(CHECKED_FLAGS) -fno-sanitize=shift
CHECKED_OBJECTS := $(SOURCES:%=$(CHECKED)/%.o) $(TESTS:%=$(CHECKED)/%.o)

# ---- Windows, with clang and an installed Visual Studio ----
WINDOWS := build/windows
# clang refuses the newest libraries when they are newer than it is, so the newest
# one it accepts is picked; `make VC=... KIT=...` overrides both.
VC ?= $(shell tools/find-windows-sdk.sh vc)
KIT ?= $(shell tools/find-windows-sdk.sh kit)
KIT_VERSION ?= $(shell tools/find-windows-sdk.sh kit-version)
WINDOWS_TARGET := --target=x86_64-pc-windows-msvc -Xmicrosoft-visualc-tools-root "$(VC)" \
	-Xmicrosoft-windows-sdk-root "$(KIT)" -Xmicrosoft-windows-sdk-version "$(KIT_VERSION)"
WINDOWS_FLAGS := -O2 -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DUNICODE -D_UNICODE -D_CRT_SECURE_NO_WARNINGS -D_WIN32_WINNT=0x0A00
WINDOWS_OBJECTS := $(SOURCES:%=$(WINDOWS)/%.o)
WINDOWS_LIBRARIES := -lws2_32 -luser32 -lshell32 -ladvapi32 -lpdh -lole32 -luuid

# ---- Programs for the console, which the tests send to the test console ----
# Built as a PS5 toolchain builds them, but without one: clang for the console's kind of
# system, against tests/helpers/console.h.
HELPERS := $(patsubst tests/helpers/%.c,build/helpers/%.elf,$(sort $(wildcard tests/helpers/*.c)))
HELPER_FLAGS := --target=x86_64-unknown-freebsd -std=gnu11 -O1 -fPIC -ffreestanding -nostdlibinc \
	-fno-stack-protector -fno-caret-diagnostics -Wall -Wextra -Werror

ONLY ?=
PARTS ?= 6

.PHONY: all linux windows package test test-windows lint format clean
all: linux $(if $(VC),windows)
linux: $(LINUX)/ps5test
windows: $(WINDOWS)/ps5test.exe
package: $(LINUX)/ps5test $(if $(VC),$(WINDOWS)/ps5test.exe)
	tools/package.sh $(VERSION) $^

$(LINUX)/ps5test: $(LINUX_OBJECTS) $(LINUX)/src/main.cpp.o
	$(CXX) $(LINUX_FLAGS) -static-libstdc++ -static-libgcc \
		$(foreach name,strtoll strtoul strtoull sscanf,-Wl,--wrap=__isoc23_$(name)) -Wl,--wrap=arc4random $^ -o $@
$(WINDOWS)/ps5test.exe: $(WINDOWS_OBJECTS) $(WINDOWS)/src/main.cpp.o
	$(CXX) $(WINDOWS_TARGET) -fuse-ld=lld $^ $(WINDOWS_LIBRARIES) -o $@

$(LINUX)/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(LINUX_FLAGS) -c $< -o $@
$(LINUX)/%.c.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LINUX_FLAGS) -c $< -o $@
$(CHECKED)/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(CHECKED_FLAGS) -Itests -c $< -o $@
$(CHECKED)/%.c.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(CHECKED_C_FLAGS) -c $< -o $@
$(WINDOWS)/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(WINDOWS_TARGET) $(CXXFLAGS) $(WINDOWS_FLAGS) -Itests -c $< -o $@
$(WINDOWS)/%.c.o: %.c
	@mkdir -p $(@D)
	$(CC) $(WINDOWS_TARGET) $(CFLAGS) $(WINDOWS_FLAGS) -c $< -o $@

# These have files inside, see src/service/texts.cpp.
$(LINUX)/src/service/texts.cpp.o $(CHECKED)/src/service/texts.cpp.o $(WINDOWS)/src/service/texts.cpp.o: \
	src/service/page.html docs/TESTS.md

build/helpers/%.elf: tests/helpers/%.c tests/helpers/console.h
	@mkdir -p $(@D)
	$(CC) $(HELPER_FLAGS) -shared -nostdlib -fuse-ld=lld -Wl,-z,max-page-size=0x4000 $< -o $@
# The test program has them inside.
$(CHECKED)/tests/unit/fixture.cpp.o $(WINDOWS)/tests/unit/fixture.cpp.o: $(HELPERS)

$(CHECKED)/unit_tests: $(CHECKED_OBJECTS)
	$(CXX) $(CHECKED_FLAGS) $^ -o $@
$(WINDOWS)/unit_tests.exe: $(WINDOWS_OBJECTS) $(TESTS:%=$(WINDOWS)/%.o)
	$(CXX) $(WINDOWS_TARGET) -fuse-ld=lld $^ $(WINDOWS_LIBRARIES) -o $@

test: $(CHECKED)/unit_tests
	tools/run-tests.sh $< $(PARTS) "$(ONLY)"
test-windows: $(WINDOWS)/unit_tests.exe
	tools/run-tests.sh $< $(PARTS) "$(ONLY)"

CODE := $(sort $(wildcard src/*.cpp src/*/*.cpp src/*/*.hpp tests/*/*.cpp tests/*/*.hpp tests/helpers/*.c tests/helpers/*.h))
# Another version of clang-format breaks some lines elsewhere, so there is one for everybody.
FORMAT ?= $(shell command -v clang-format-18 || command -v clang-format)
format:
	@$(or $(FORMAT),echo "clang-format is needed (clang-format-18)"; false) -i $(CODE)
lint:
	@tools/lint.sh $(CODE)

clean:
	rm -rf build

-include $(shell find build -name '*.d' 2>/dev/null)
