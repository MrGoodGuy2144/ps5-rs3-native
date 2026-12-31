# RS3 Native. "make app" builds dist/PPSA84173 and its ZIP, "make test" checks everything on this PC,
# "make pc" builds the PC loader.
SHELL := /bin/bash
# ninja, if it is not installed: taken from this folder
NINJA_DIR ?= $(HOME)/Projects/ps5-motherload/.deps/venv/bin
export PATH := $(PATH):$(NINJA_DIR)
export PS5_CLANG ?= /usr/bin/clang
export USE_CCACHE ?= 0
export BUILD_JOBS ?= 4
export APP_SOURCE_DIR ?= src/ps5
export APP_EXTRA_SOURCES ?= src/loader/image.c src/loader/pageprot.c src/loader/stubs.S
export APP_INCLUDE_PATHS ?= src/loader src/ps5
export APP_ASSETS ?=
.PHONY: app test pc check
app: check
	nice -n 19 bash tools/build.sh Folder
	bash scripts/check-elf-ps5.sh
check:
	python3 -I scripts/check-fragments.py --status
test: check
	bash tests/run.sh
pc:
	bash scripts/build.sh
