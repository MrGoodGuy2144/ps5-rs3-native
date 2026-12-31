# RS3N probe TLS. "make" builds the app folder dist/PPSA84171, "make test" checks it on this PC.
SHELL := /bin/bash
export PS5_CLANG ?= /usr/bin/clang
export USE_CCACHE ?= 0
export BUILD_JOBS ?= 6
export APP_ASSETS ?=
.PHONY: app test
app:
	bash tools/build.sh Folder
	bash tests/check-elf.sh
test:
	bash tests/host.sh
