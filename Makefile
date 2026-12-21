CROSS_COMPILE ?= arm-linux-gnueabihf-
CC            := $(CROSS_COMPILE)gcc
STRIP         := $(CROSS_COMPILE)strip

# Paths are overridable: make NUGGET_DIR=/path/to/nugget/main FFMPEG_DIR=/path/to/ffmpeg
NUGGET_DIR ?= ../!nugget/main
LIBY1_DIR  ?= $(NUGGET_DIR)/liby1
VIDEO_DIR  ?= $(NUGGET_DIR)/video
STAGE_DIR  ?= dist
FFMPEG_DIR ?= third_party/ffmpeg_arm_static
VERSION    ?= $(shell git describe --tags --always --dirty 2>/dev/null || echo dev)
CFLAGS     := -O2 -Wall -Wextra -D_FILE_OFFSET_BITS=64 -D_TIME_BITS=64 -MMD -MP -DPEAR_VERSION=\"$(VERSION)\" -I$(LIBY1_DIR)/include -I$(VIDEO_DIR)/include -Ithird_party -I$(FFMPEG_DIR)/include
LDFLAGS    := $(LIBY1_DIR)/build/liby1.a $(LIBY1_DIR)/third_party/fdk-aac/lib/libfdk-aac.a $(FFMPEG_DIR)/lib/libavformat.a $(FFMPEG_DIR)/lib/libavcodec.a $(FFMPEG_DIR)/lib/libswresample.a $(FFMPEG_DIR)/lib/libavutil.a -lpthread -lm -ldl

TARGET    := build/pear
SRCS      := src/main.c src/ui_gfx.c src/ipod_db.c src/audio_player.c src/album_art.c src/photos.c src/video_player.c src/lyrics.c src/inni_theme.c src/pear_features.c
OBJS      := $(patsubst src/%.c,build/%.o,$(SRCS))

.PHONY: all clean stage

all: $(TARGET)

build:
	mkdir -p build

$(LIBY1_DIR)/build/liby1.a:
	$(MAKE) -C $(LIBY1_DIR) CROSS_COMPILE=$(CROSS_COMPILE)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS) $(LIBY1_DIR)/build/liby1.a Makefile
	$(CC) $(OBJS) -o $@ $(LDFLAGS)
	$(STRIP) --strip-unneeded $@

stage: $(TARGET)
	mkdir -p $(STAGE_DIR)/.pear/fonts
	mkdir -p $(STAGE_DIR)/.pear/icons
	rm -rf $(STAGE_DIR)/.pear/lib
	cp $(TARGET) $(STAGE_DIR)/.pear/pear
	cp -f assets/fonts/*.ttf assets/fonts/*.otf $(STAGE_DIR)/.pear/fonts/ 2>/dev/null || true
	mkdir -p $(STAGE_DIR)/.pear/bitmaps
	cp -f assets/bitmaps/*.png $(STAGE_DIR)/.pear/bitmaps/
	cp assets/icons/*.svg $(STAGE_DIR)/.pear/icons/
	cp assets/APP_MANIFEST.NUG $(STAGE_DIR)/.pear/APP_MANIFEST.NUG
	cp assets/APP_ICN.PNG $(STAGE_DIR)/.pear/APP_ICN.PNG

-include $(OBJS:.o=.d)

clean:
	rm -rf build
