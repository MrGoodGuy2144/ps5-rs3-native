# RS3 Native. "make app" builds dist/PPSA84173 and its ZIP, "make release" the download for players,
# "make test" checks everything on this PC,
# "make pc" builds the PC loader.
SHELL := /bin/bash
# ninja, if it is not installed: taken from this folder
NINJA_DIR ?= $(HOME)/Projects/ps5-motherload/.deps/venv/bin
export PATH := $(PATH):$(NINJA_DIR)
export PS5_CLANG ?= /usr/bin/clang
export USE_CCACHE ?= 0
export BUILD_JOBS ?= 4
GL_SDK := .local/gl-sdk
export APP_SOURCE_DIR ?= src/ps5
# zlib 1.3.2, the copy that setup-native-dependencies.sh checks
ZLIB := $(addprefix .deps/native/zlib/zlib-1.3.2/,adler32.c crc32.c inflate.c inffast.c inftrees.c zutil.c compress.c uncompr.c deflate.c trees.c)
export APP_EXTRA_SOURCES ?= src/loader/image.c src/loader/pageprot.c src/loader/stubs.S $(ZLIB)
export APP_INCLUDE_PATHS ?= src/loader src/ps5 third_party/mimalloc/include $(GL_SDK)/sdk/include
# The OpenGL driver, built by "make driver" (driver/README.md)
export APP_OPENGL_SDK ?= $(GL_SDK)
export APP_ASSETS ?= .local/assets
.PHONY: app test pc check driver assets release
# The download for players: dist/RS3-Native-<version>-PS5.zip with the app folder in it, and its checksum
release: app
	@strings -a dist/PPSA84173/eboot.bin | grep -qF "$(CURDIR)" && { echo "this PC's folder names are in the app"; exit 1; } || true
	v=$$(python3 -I -c 'import json;a=json.load(open("sce_sys/param.json"))["contentVersion"].split(".");print(f"{int(a[0])}.{int(a[1][:2])}.{int(a[1][2])}")') && \
	  cd dist && cp PPSA84173.zip "RS3-Native-$$v-PS5.zip" && sha256sum "RS3-Native-$$v-PS5.zip" | tee "RS3-Native-$$v-PS5.zip.sha256"
assets: driver
	bash scripts/assets.sh
driver:
	bash driver/build.sh
app: check driver assets
	nice -n 19 bash tools/build.sh Folder
	bash scripts/check-elf-ps5.sh
	bash scripts/check-names.sh build/obj $(GL_SDK)/sdk/lib/*.a
check:
	python3 -I scripts/check-fragments.py --status
test: check
	bash tests/run.sh
pc:
	bash scripts/build.sh
