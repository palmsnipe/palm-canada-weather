SHELL := /bin/bash

include app.mk

ROOT := $(CURDIR)
PROJECTS_DIR := $(abspath $(ROOT)/..)
TOOLCHAIN_ROOT ?= $(if $(PALM_TOOLCHAIN_ROOT),$(PALM_TOOLCHAIN_ROOT),$(PROJECTS_DIR)/palm-toolchain)
PALM_TLS_ROOT ?= $(PROJECTS_DIR)/palm-tls
PREFIX := $(if $(PALM_TOOLCHAIN_PREFIX),$(PALM_TOOLCHAIN_PREFIX),$(TOOLCHAIN_ROOT)/.toolchain/prefix)
SDK := $(PREFIX)/palmdev/sdk/include
TLS_LIB := $(PALM_TLS_ROOT)/library
HTTP_COMPONENT := $(PALM_TLS_ROOT)/components/http
TLS_PROFILE ?= modern
TLS_ARCH ?= 68K
BUILD_PALM_TLS ?= 1
ifeq ($(filter full modern tls13,$(TLS_PROFILE)),)
$(error Unknown TLS_PROFILE '$(TLS_PROFILE)'; choose full, modern, or tls13)
endif
ifeq ($(filter 68K Arm,$(TLS_ARCH)),)
$(error Unknown TLS_ARCH '$(TLS_ARCH)'; choose 68K or Arm)
endif
TLS_PROFILE_SUFFIX := $(if $(filter full,$(TLS_PROFILE)),,$(if $(filter modern,$(TLS_PROFILE)),-Modern,-TLS13))
TLS_PRC := $(TLS_LIB)/build/palm/PalmTLS$(TLS_ARCH)$(TLS_PROFILE_SUFFIX).prc
CC := $(PREFIX)/bin/m68k-none-elf-gcc
OBJCOPY := $(PREFIX)/bin/m68k-none-elf-objcopy
SIZE := $(PREFIX)/bin/m68k-none-elf-size
PILRC := $(PREFIX)/bin/pilrc
BUILD_PRC := $(PREFIX)/bin/build-prc
HOST_CC ?= cc
MAGICK ?= $(shell command -v magick 2>/dev/null || command -v convert 2>/dev/null || printf magick)
PROFILE ?= debug
BUILD_DIR := $(ROOT)/build/$(PROFILE)
ELF := $(BUILD_DIR)/code0001.68k.elf
CODE := $(BUILD_DIR)/code0001.bin
PRC := $(BUILD_DIR)/$(APP_ID).prc
BASE_RO := $(BUILD_DIR)/$(APP_ID)-base.ro
MAP := $(BUILD_DIR)/$(APP_ID).map
SOURCES := src/main.c src/canweather_parser.c src/current_view.c \
	src/forecast_view.c src/city_search.c src/weather_icons.c \
	src/radar_view.c src/radar_image.c src/third_party/puff/puff.c \
	src/canweather_http.c src/http_body.c src/startup.c
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SOURCES)) \
	$(BUILD_DIR)/http.o
DEPS := $(OBJECTS:.o=.d)
HOST_TEST := $(ROOT)/build/host/canweather_parser_test
BODY_HOST_TEST := $(ROOT)/build/host/http_body_test
RADAR_HOST_TEST := $(ROOT)/build/host/radar_image_test
WEATHER_GIFS := $(wildcard $(ROOT)/resources/weather-canada/*.gif)
WEATHER_PNGS := $(wildcard $(ROOT)/resources/weather-canada-hd/*.png)
WEATHER_RCP := $(BUILD_DIR)/weather-icons.rcp

SDK_INCLUDES := -isystem$(SDK) -isystem$(SDK)/Core \
	-isystem$(SDK)/Core/Hardware -isystem$(SDK)/Core/System \
	-isystem$(SDK)/Core/UI -isystem$(SDK)/Dynamic \
	-isystem$(SDK)/Libraries -isystem$(SDK)/Libraries/PalmOSGlue
ABI_FLAGS := -Wno-multichar -m68000 -mno-align-int -mpcrel -fpic \
	-fshort-enums -mshort
WARN_FLAGS := -Wall -Wextra -Wsign-compare -Wno-unused-parameter \
	-Wno-old-style-declaration
COMMON_FLAGS := $(ABI_FLAGS) $(WARN_FLAGS) -std=gnu17 -fno-merge-constants \
	-MMD -MP -ffunction-sections -fdata-sections -DPALMOS \
	-I$(ROOT)/src -I$(ROOT)/resources \
	-I$(TLS_LIB)/include -I$(HTTP_COMPONENT)/include $(SDK_INCLUDES)
PROFILE_FLAGS := $(if $(filter release,$(PROFILE)),-Os,-Os -g -ggdb)
LDFLAGS := $(ABI_FLAGS) $(PROFILE_FLAGS) -nostartfiles -Wl,--gc-sections \
	-Wl,-T,$(ROOT)/toolchain/linker.lkr -Wl,-Map,$(MAP)

.PHONY: all prerequisites dependencies debug release test test-host test-prc \
	assets clean

all: debug

prerequisites:
	@test -x "$(CC)" || { echo "Palm toolchain not found at $(PREFIX). Bootstrap $(TOOLCHAIN_ROOT) first." >&2; exit 1; }
	@test -f "$(TLS_LIB)/include/palm_tls.h" || { echo "PalmTLS not found at $(PALM_TLS_ROOT)." >&2; exit 1; }
	@test -f "$(HTTP_COMPONENT)/src/http.c" || { echo "PalmTLS HTTP component not found at $(HTTP_COMPONENT)." >&2; exit 1; }
	@command -v node >/dev/null || { echo "Node.js is required." >&2; exit 1; }
	@command -v python3 >/dev/null || { echo "Python 3 is required." >&2; exit 1; }
	@python3 -c 'import PIL' >/dev/null 2>&1 || { echo "Pillow is required; see the repository README." >&2; exit 1; }
	@command -v $(MAGICK) >/dev/null || { echo "ImageMagick is required." >&2; exit 1; }

dependencies: prerequisites
ifeq ($(BUILD_PALM_TLS),1)
	@$(MAKE) -C $(PALM_TLS_ROOT) bootstrap
	@$(MAKE) -C $(TLS_LIB) TLS_PROFILE=$(TLS_PROFILE) test-prc
else
	@echo "Using PalmTLS source without rebuilding its installable libraries."
endif

debug: dependencies
	@$(MAKE) PROFILE=debug $(ROOT)/build/debug/$(APP_ID).prc

release: dependencies
	@$(MAKE) PROFILE=release $(ROOT)/build/release/$(APP_ID).prc
	node $(TOOLCHAIN_ROOT)/tools/validate-prc.mjs \
		$(ROOT)/build/release/$(APP_ID).prc \
		'$(APP_NAME)' $(APP_TYPE) $(APP_CREATOR)

$(BUILD_DIR):
	@mkdir -p $@

$(BUILD_DIR)/%.o: src/%.c app.mk | $(BUILD_DIR)
	@mkdir -p $(dir $@)
	$(CC) $(COMMON_FLAGS) $(PROFILE_FLAGS) -DAPP_VERSION='"$(APP_VERSION)"' \
		-DMIN_OS_MAJOR=$(MIN_OS_MAJOR) -DMIN_OS_MINOR=$(MIN_OS_MINOR) \
		-c $< -o $@

$(BUILD_DIR)/http.o: $(HTTP_COMPONENT)/src/http.c \
		$(HTTP_COMPONENT)/include/http.h | $(BUILD_DIR)
	$(CC) $(COMMON_FLAGS) $(PROFILE_FLAGS) -c $< -o $@

$(ELF): $(OBJECTS) toolchain/linker.lkr
	$(CC) -o $@.stage1 $(LDFLAGS) -Wl,--emit-relocs $(OBJECTS)
	node $(TOOLCHAIN_ROOT)/tools/generate-m68k-relocs.mjs $@.stage1 \
		$(BUILD_DIR)/reloc_offsets.s $(PREFIX)/bin/m68k-none-elf-readelf
	$(CC) $(ABI_FLAGS) -c $(BUILD_DIR)/reloc_offsets.s \
		-o $(BUILD_DIR)/reloc_offsets.o
	$(CC) -o $@ $(LDFLAGS) -Wl,--emit-relocs $(OBJECTS) \
		$(BUILD_DIR)/reloc_offsets.o
	rm -f $@.stage1

$(CODE): $(ELF)
	$(OBJCOPY) -O binary $< $@ -j .vec -j .relocations -j .text

$(BUILD_DIR)/icon-mono.bmp: resources/icon.svg | $(BUILD_DIR)
	$(MAGICK) $< -transparent '#ff00ff' -background white -alpha remove \
		-colorspace gray -threshold 55% -type bilevel -compress none BMP3:$@

$(BUILD_DIR)/icon-color.bmp: resources/icon.svg | $(BUILD_DIR)
	$(MAGICK) $< -background '#ff00ff' -alpha remove -colors 256 \
		-compress none BMP3:$@

$(WEATHER_RCP): tools/generate_weather_icons.py $(WEATHER_GIFS) \
		$(WEATHER_PNGS) | $(BUILD_DIR)
	python3 $< --source resources/weather-canada \
		--source-hd resources/weather-canada-hd --output $(BUILD_DIR)/wc \
		--rcp $@

$(PRC): $(CODE) $(BUILD_DIR)/icon-mono.bmp $(BUILD_DIR)/icon-color.bmp \
		$(WEATHER_RCP) resources/app.rcp resources/resource.h \
		resources/cities.bin app.mk
	cd $(BUILD_DIR) && $(PILRC) -ro -o $(BASE_RO) \
		-creator $(APP_CREATOR) -type $(APP_TYPE) -name '$(APP_NAME)' \
		-I $(ROOT)/resources -I $(BUILD_DIR) $(ROOT)/resources/app.rcp
	$(BUILD_PRC) --no-check -o $(PRC) -n '$(APP_NAME)' \
		-c $(APP_CREATOR) -t $(APP_TYPE) $(BASE_RO)
	$(SIZE) $(ELF)
	@echo "Built $(PRC)"

$(HOST_TEST): tests/test_canweather_parser.c src/canweather_parser.c \
		src/canweather_parser.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c99 -Wall -Wextra -Werror -Isrc \
		tests/test_canweather_parser.c src/canweather_parser.c -o $@

$(BODY_HOST_TEST): tests/test_http_body.c tests/palm-stubs/PalmOS.h \
		src/http_body.c src/http_body.h src/canweather_http.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c99 -Wall -Wextra -Werror -Itests/palm-stubs -Isrc \
		tests/test_http_body.c src/http_body.c -o $@

$(RADAR_HOST_TEST): tests/test_radar_image.c tests/palm-stubs/PalmOS.h \
		src/radar_image.c src/radar_image.h src/third_party/puff/puff.c \
		src/third_party/puff/puff.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c99 -Wall -Wextra -Werror -Itests/palm-stubs -Isrc \
		tests/test_radar_image.c src/radar_image.c \
		src/third_party/puff/puff.c -o $@

test-host: $(HOST_TEST) $(RADAR_HOST_TEST) $(BODY_HOST_TEST)
	$(HOST_TEST)
	$(BODY_HOST_TEST)
	$(RADAR_HOST_TEST)
	python3 tests/test_city_catalog.py

test-prc: debug
	node $(TOOLCHAIN_ROOT)/tools/validate-prc.mjs $(PRC) \
		'$(APP_NAME)' $(APP_TYPE) $(APP_CREATOR)

test: test-host test-prc

assets:
	python3 tools/update_weather_assets.py
	python3 tools/update_city_catalog.py

clean:
	rm -rf build

-include $(DEPS)
