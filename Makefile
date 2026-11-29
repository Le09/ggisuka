# Cross-compile the proxy dinput8.dll (32-bit) for ggdx.exe.
CC      := i686-w64-mingw32-gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 -fno-stack-protector
LDFLAGS := -shared -static-libgcc -Wl,--kill-at -Wl,--enable-stdcall-fixup -s
LDLIBS  := -lkernel32 -luser32 -lgdi32

GAME_DIR ?= $(HOME)/.local/share/Steam/steamapps/common/GUILTY GEAR ISUKA

SRCS := $(wildcard src/*.c)
ASMS := $(wildcard src/*.S)
OBJS := $(SRCS:src/%.c=build/%.o) $(ASMS:src/%.S=build/%.o)
DLL  := build/dinput8.dll
MAPPER := build/isuka_mapper.exe

# Proton used to run the mapper in the game's prefix (make map).
STEAM_DIR  ?= $(HOME)/.local/share/Steam
PROTON     ?= $(STEAM_DIR)/steamapps/common/Proton 9.0 (Beta)
COMPAT_DIR ?= $(STEAM_DIR)/steamapps/compatdata/267900

VERSION ?= $(shell git describe --tags --always --dirty 2>/dev/null || echo dev)
DIST    := build/isuka-mod-$(VERSION).zip

.PHONY: all clean install uninstall map dist FORCE

all: $(DLL) $(MAPPER)

$(MAPPER): tools/mapper/mapper.c | build
	$(CC) $(CFLAGS) -mwindows -s -o $@ $< -ldinput8 -ldxguid -luser32 -lgdi32

build:
	mkdir -p build

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CFLAGS) -Ibuild -c $< -o $@

build/%.o: src/%.S | build
	$(CC) -c $< -o $@

# Version label (+R.<git describe>): rewritten only when it changes.
build/version.h: FORCE | build
	@echo '#define MOD_VERSION "$(VERSION)"' > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv $@.tmp $@
build/overlay.o: build/version.h
FORCE:

build/assets.o: build/plusr.bin
build/plusr.bin: assets/plusr.png tools/logo/pack.py | build
	python3 tools/logo/pack.py $< $@

$(DLL): $(OBJS) src/dinput8.def
	$(CC) $(LDFLAGS) -o $@ $(OBJS) src/dinput8.def $(LDLIBS)

install: $(DLL) $(MAPPER)
	@test -f "$(GAME_DIR)/ggdx.exe" || { echo "ggdx.exe not found in GAME_DIR=$(GAME_DIR)"; exit 1; }
	cp "$(DLL)" "$(GAME_DIR)/dinput8.dll"
	cp "$(MAPPER)" "$(GAME_DIR)/isuka_mapper.exe"
	@test -f "$(GAME_DIR)/isuka_mod.ini" || cp isuka_mod.ini.example "$(GAME_DIR)/isuka_mod.ini"
	@echo 'Installed. Steam launch options: WINEDLLOVERRIDES="dinput8=n,b" %command%'

# Run the mapper with Proton, in the game's prefix (same DirectInput as the game).
# dinput8=b: use Wine's own dinput8, not the mod's proxy sitting in that folder.
map: install
	cd "$(GAME_DIR)" && WINEDLLOVERRIDES="dinput8=b" STEAM_COMPAT_DATA_PATH="$(COMPAT_DIR)" \
	  STEAM_COMPAT_CLIENT_INSTALL_PATH="$(STEAM_DIR)" "$(PROTON)/proton" run isuka_mapper.exe

# Tester package: the DLL, the mapper, the example ini and INSTALL.md.
dist: $(DLL) $(MAPPER)
	rm -rf build/dist && mkdir -p build/dist
	cp $(DLL) $(MAPPER) isuka_mod.ini.example INSTALL.md install.sh build/dist/
	rm -f build/isuka-mod-*.zip && cd build/dist && zip -q ../$(notdir $(DIST)) *
	@echo "Package: $(DIST)"

uninstall:
	rm -f "$(GAME_DIR)/dinput8.dll" "$(GAME_DIR)/isuka_mapper.exe"

clean:
	rm -rf build
