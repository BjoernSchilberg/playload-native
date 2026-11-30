# Playload native player. `make` builds for this machine, `make rgb30` cross-builds aarch64.
PLAYLOAD ?= vendor/playload
QJS      := vendor/quickjs
QJS_SRC  := $(QJS)/quickjs.c $(QJS)/libregexp.c $(QJS)/libunicode.c $(QJS)/cutils.c $(QJS)/xsum.c
SRC      := src/main.c src/ay.c

CC       ?= cc
OPT      ?= -O2
CFLAGS   := $(OPT) -std=gnu11 -I$(QJS) -Ibuild -D_GNU_SOURCE -DQJS_BUILD_LIBC=0
SDL_CFLAGS ?= $(shell sdl2-config --cflags)
SDL_LIBS   ?= $(shell sdl2-config --libs)
LIBS     := $(SDL_LIBS) -lz -lm -lpthread -ldl

OUT ?= build/playload

all: $(OUT) build/node_host.mjs build/games

# Examples and Playload Arcade links for the menu (games/ next to the program).
build/games: scripts/games.mjs $(PLAYLOAD)/data/arcade.json
	node scripts/games.mjs $(PLAYLOAD) $@
	@touch $@

build/host_bundle.js: js/build.mjs js/host.js js/segmenter.js js/segments.js js/globals.js $(wildcard $(PLAYLOAD)/src/engine/*.js)
	@mkdir -p build
	node js/build.mjs js/host.js $@

build/node_host.mjs: js/build.mjs js/node-host.js js/host.js js/segmenter.js js/segments.js js/globals.js $(wildcard $(PLAYLOAD)/src/engine/*.js)
	@mkdir -p build
	node js/build.mjs js/node-host.js $@ node

build/host_bundle.h: build/host_bundle.js
	cd build && xxd -i host_bundle.js > host_bundle.h

$(OUT): $(SRC) src/ay.h build/host_bundle.h $(QJS_SRC)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -w -o $@ $(SRC) $(QJS_SRC) $(LIBS)

clean:
	rm -rf build dist

.PHONY: all clean

# Cross-build for the RGB30 (aarch64, glibc 2.28) in an emulated Debian buster container.
rgb30: build/host_bundle.h build/node_host.mjs
	podman build --arch arm64 -t playload-rgb30-build -f Containerfile.rgb30 .
	podman run --rm --arch arm64 -v "$(CURDIR)":/w:Z -w /w playload-rgb30-build \
	  make OUT=build/rgb30/playload OPT="-O2 -mcpu=cortex-a55" build/rgb30/playload
	$(MAKE) dist

# Node.js for the port: the official arm64 build (needs glibc >= 2.28), checked against its SHA-256.
NODE_VERSION = v24.22.3
NODE_SHA256 = 6e51a2ada00f0011cc266f65d98922b403d7ad88f809ca2aa615a5fe1ce6e86c
NODE_TAR = build/node-$(NODE_VERSION)-linux-arm64.tar.xz

$(NODE_TAR):
	mkdir -p build
	curl -fL -o $@.part https://nodejs.org/dist/$(NODE_VERSION)/node-$(NODE_VERSION)-linux-arm64.tar.xz
	echo "$(NODE_SHA256)  $@.part" | sha256sum -c -
	mv $@.part $@

# Port folder for ArkOS-style firmwares: copy dist/ports/* to /roms/ports/.
dist: build/rgb30/playload build/games $(NODE_TAR)
	rm -rf dist && mkdir -p dist/ports/playload/games
	cp build/rgb30/playload build/node_host.mjs dist/ports/playload/
	cp build/games/* dist/ports/playload/games/
	cp port/Playload.sh dist/ports/
	cp README.md LICENSE dist/ports/playload/
	cp $(PLAYLOAD)/LICENSE dist/ports/playload/LICENSE-playload
	cp $(QJS)/LICENSE dist/ports/playload/LICENSE-quickjs
	tar -xJOf $(NODE_TAR) node-$(NODE_VERSION)-linux-arm64/bin/node > dist/ports/playload/node
	tar -xJOf $(NODE_TAR) node-$(NODE_VERSION)-linux-arm64/LICENSE > dist/ports/playload/LICENSE-node
	chmod +x dist/ports/playload/node
	cd dist && zip -qr playload-rgb30.zip ports

.PHONY: rgb30 dist
