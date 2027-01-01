PS5_PAYLOAD_SDK ?= $(HOME)/.local/opt/ps5-payload-sdk
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
OUT ?= ../../build/rs3n-threads.elf
$(OUT): main.c
	$(CC) -O1 -Wall -o $@ $<
