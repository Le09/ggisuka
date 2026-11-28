# Cross-compile the proxy dinput8.dll (32-bit) for ggdx.exe.
CC      := i686-w64-mingw32-gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -fno-stack-protector
LDFLAGS := -shared -static-libgcc -Wl,--kill-at -Wl,--enable-stdcall-fixup -s
LDLIBS  := -lkernel32 -luser32

GAME_DIR ?= $(HOME)/.local/share/Steam/steamapps/common/GUILTY GEAR ISUKA

SRCS := $(wildcard src/*.c)
ASMS := $(wildcard src/*.S)
OBJS := $(SRCS:src/%.c=build/%.o) $(ASMS:src/%.S=build/%.o)
DLL  := build/dinput8.dll

.PHONY: all clean install uninstall

all: $(DLL)

build:
	mkdir -p build

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: src/%.S | build
	$(CC) -c $< -o $@

$(DLL): $(OBJS) src/dinput8.def
	$(CC) $(LDFLAGS) -o $@ $(OBJS) src/dinput8.def $(LDLIBS)

install: $(DLL)
	@test -f "$(GAME_DIR)/ggdx.exe" || { echo "ggdx.exe not found in GAME_DIR=$(GAME_DIR)"; exit 1; }
	cp "$(DLL)" "$(GAME_DIR)/dinput8.dll"
	@echo 'Installed. Steam launch options: WINEDLLOVERRIDES="dinput8=n,b" %command%'

uninstall:
	rm -f "$(GAME_DIR)/dinput8.dll"

clean:
	rm -rf build
