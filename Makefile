#
# Standalone Makefile for AROMA Installer (Modern Android Custom Recovery & Linux Host)
#
# Usage:
#   Host build (testing):
#     make
#   Universal Android 9-17 (API 28, arm64, 4KB & 16KB page-aligned) static recovery binary:
#     make ANDROID_NDK=/path/to/android-ndk ARCH=arm64 API=28 STATIC=1
#   Android 9-17 32-bit ARM static recovery binary (legacy 32-bit devices):
#     make ANDROID_NDK=/path/to/android-ndk ARCH=arm API=28 STATIC=1
#   Android 9-17 x86_64 static recovery binary:
#     make ANDROID_NDK=/path/to/android-ndk ARCH=x86_64 API=28 STATIC=1
#   Package flashable custom recovery ZIP (with universal 64-bit-safe POSIX updater):
#     make recovery-zip
#   Run verification tests:
#     make test
#

AROMA_NAME    ?= AROMA Installer
AROMA_VERSION ?= 2.70RC2-a17
AROMA_BUILD   ?= $(shell date +%y%m%d%H)
AROMA_CN      ?= Flamboyan-A17

ARCH          ?= $(shell uname -m)
# API 28 (Android 9) + static linking + 16KB ELF alignment works on ALL Android 9-17 devices
API           ?= 28
STATIC        ?= 0

ifneq ($(strip $(ANDROID_NDK)),)
  NDK_HOST_TAG ?= linux-x86_64
  NDK_BIN      := $(ANDROID_NDK)/toolchains/llvm/prebuilt/$(NDK_HOST_TAG)/bin
  ifeq ($(ARCH),arm64)
    CC := $(NDK_BIN)/aarch64-linux-android$(API)-clang
  else ifeq ($(ARCH),aarch64)
    CC := $(NDK_BIN)/aarch64-linux-android$(API)-clang
  else ifeq ($(ARCH),arm)
    CC := $(NDK_BIN)/armv7a-linux-androideabi$(API)-clang
  else ifeq ($(ARCH),x86_64)
    CC := $(NDK_BIN)/x86_64-linux-android$(API)-clang
  else ifeq ($(ARCH),x86)
    CC := $(NDK_BIN)/i686-linux-android$(API)-clang
  endif
endif

CC ?= gcc

OUT_DIR := out
OBJ_DIR := $(OUT_DIR)/obj
TARGET  := $(OUT_DIR)/aroma_installer

CFLAGS := -std=gnu11 -O2 -Iinclude -Isrc \
          -DFT2_BUILD_LIBRARY=1 -DDARWIN_NO_CARBON -D_AROMA_NODEBUG -DNO_ADLER32_VEC \
          -fdata-sections -ffunction-sections -fPIC -DPIC \
          -DAROMA_NAME="\"$(AROMA_NAME)\"" \
          -DAROMA_VERSION="\"$(AROMA_VERSION)\"" \
          -DAROMA_BUILD="\"$(AROMA_BUILD)\"" \
          -DAROMA_BUILD_CN="\"$(AROMA_CN)\""

LDFLAGS := -Wl,--gc-sections -Wl,-z,max-page-size=16384
ifneq ($(strip $(ANDROID_NDK)),)
  CFLAGS += -Wno-deprecated-non-prototype
  LDLIBS := -lm
else
  LDLIBS := -lm -lpthread
endif

ifeq ($(STATIC),1)
  LDFLAGS += -static
endif

SRCS := \
  libs/zlib/adler32.c \
  libs/zlib/crc32.c \
  libs/zlib/infback.c \
  libs/zlib/inffast.c \
  libs/zlib/inflate.c \
  libs/zlib/inftrees.c \
  libs/zlib/zutil.c \
  libs/png/png.c \
  libs/png/pngerror.c \
  libs/png/pnggccrd.c \
  libs/png/pngget.c \
  libs/png/pngmem.c \
  libs/png/pngpread.c \
  libs/png/pngread.c \
  libs/png/pngrio.c \
  libs/png/pngrtran.c \
  libs/png/pngrutil.c \
  libs/png/pngset.c \
  libs/png/pngtrans.c \
  libs/png/pngvcrd.c \
  libs/minutf8/minutf8.c \
  libs/minzip/DirUtil.c \
  libs/minzip/Hash.c \
  libs/minzip/Inlines.c \
  libs/minzip/SysUtil.c \
  libs/minzip/Zip.c \
  libs/freetype/autofit/autofit.c \
  libs/freetype/base/basepic.c \
  libs/freetype/base/ftapi.c \
  libs/freetype/base/ftbase.c \
  libs/freetype/base/ftbbox.c \
  libs/freetype/base/ftbitmap.c \
  libs/freetype/base/ftglyph.c \
  libs/freetype/base/ftinit.c \
  libs/freetype/base/ftpic.c \
  libs/freetype/base/ftstroke.c \
  libs/freetype/base/ftsynth.c \
  libs/freetype/base/ftsystem.c \
  libs/freetype/base/ftlcdfil.c \
  libs/freetype/cff/cff.c \
  libs/freetype/pshinter/pshinter.c \
  libs/freetype/psnames/psnames.c \
  libs/freetype/raster/raster.c \
  libs/freetype/sfnt/sfnt.c \
  libs/freetype/smooth/smooth.c \
  libs/freetype/truetype/truetype.c \
  src/edify/expr.c \
  src/edify/lex.yy.c \
  src/edify/parser.c \
  src/controls/aroma_controls.c \
  src/controls/aroma_control_button.c \
  src/controls/aroma_control_check.c \
  src/controls/aroma_control_checkbox.c \
  src/controls/aroma_control_menubox.c \
  src/controls/aroma_control_checkopt.c \
  src/controls/aroma_control_optbox.c \
  src/controls/aroma_control_textbox.c \
  src/controls/aroma_control_threads.c \
  src/controls/aroma_control_imgbutton.c \
  src/libs/aroma_array.c \
  src/libs/aroma_drm.c \
  src/libs/aroma_freetype.c \
  src/libs/aroma_graph.c \
  src/libs/aroma_input.c \
  src/libs/aroma_languages.c \
  src/libs/aroma_libs.c \
  src/libs/aroma_memory.c \
  src/libs/aroma_png.c \
  src/libs/aroma_recovery.c \
  src/libs/aroma_zip.c \
  src/main/aroma_ui.c \
  src/main/aroma_installer.c \
  src/main/aroma.c

OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(SRCS))

.PHONY: all clean zip recovery-zip test

all: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

$(OBJ_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

zip: $(TARGET)
	./tools/build_recovery_zip.sh $(TARGET) $(OUT_DIR)/aroma.zip

recovery-zip: $(TARGET)
	./tools/build_recovery_zip.sh $(TARGET) $(OUT_DIR)/aroma-recovery.zip

test: $(TARGET)
	$(CC) -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Iinclude -Isrc -D_AROMA_NODEBUG -o $(OUT_DIR)/test_android17 tests/test_android17.c src/libs/aroma_drm.c src/libs/aroma_recovery.c src/libs/aroma_memory.c libs/minzip/SysUtil.c -lm
	./$(OUT_DIR)/test_android17 $(TARGET)

clean:
	rm -rf $(OBJ_DIR) $(TARGET) $(OUT_DIR)/test_android17 $(OUT_DIR)/aroma.zip $(OUT_DIR)/aroma-recovery.zip
