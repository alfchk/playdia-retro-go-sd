# Playdia disc player for Retro-Go SD.   make  -> playdia.bin   (arm-none-eabi-gcc, python3 with Pillow)
CORE_NAME  := playdia
CORE_ENTRY := app_main_playdia
CHD := src/chd
CORE_C_SOURCES := src/main_playdia.c src/player.c src/ak8000.c src/xa.c src/disc_chd.c \
  $(addprefix $(CHD)/,chd_alloc.c libchdr_chd.c libchdr_cdrom.c libchdr_flac.c libchdr_bitstream.c libchdr_huffman.c \
  lzma/LzmaDec.c zlib/adler32.c zlib/inffast.c zlib/inflate.c zlib/inftrees.c zlib/zutil.c)
CORE_C_INCLUDES := -Isrc -I$(CHD) -I$(CHD)/include -I$(CHD)/include/libchdr -I$(CHD)/lzma -I$(CHD)/zlib
CORE_C_DEFS := -DTARGET_GNW -DZ7_ST -DZ_SOLO -DNO_GZIP
GNW_CORE_SDK ?= sdk
BUILD_DIR ?= build
OPT := -O2
include $(GNW_CORE_SDK)/Makefile
.PHONY: pack
pack: $(TARGET_BIN)
	python3 $(GNW_CORE_SDK)/tools/pack_core.py --elf $(TARGET_ELF) --bin $(TARGET_BIN) \
	  --system name="Playdia",dirname=playdia,ext="cue chd",parse=cdrom,pad_logo=src/assets/pad.png,header_logo=src/assets/header.png \
	  --core-name "Playdia" --version v0.1.3 --nm arm-none-eabi-nm --objcopy arm-none-eabi-objcopy --out playdia.bin
all: pack
