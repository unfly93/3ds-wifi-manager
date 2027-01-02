export DEVKITPRO ?= /opt/devkitpro
export DEVKITARM ?= $(DEVKITPRO)/devkitARM

TARGET     := 3ds-wifi-manager
BUILD      := build
OUTPUT     := output
SOURCES    := source
ROMFS      := romfs

APP_TITLE  := 3DS Wi-Fi Manager
APP_DESC   := Unlimited UTF-8 Wi-Fi Manager for 3DS
APP_AUTHOR := 3ds-homebrew

include $(DEVKITARM)/3ds_rules

CTR_I18N_DIR        := third_party/ctr-i18n
CTR_I18N_ENABLE_3DS := 1
CTR_I18N_ENABLE_C2D := 1
include $(CTR_I18N_DIR)/ctr_i18n.mk

I18N_IDS_H  := $(BUILD)/app_i18n_ids.h
I18N_DATA_C := $(BUILD)/app_i18n_data.c

LIBCTRU    ?= $(DEVKITPRO)/libctru

ARCH       := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS     := -g -Wall -Wextra -Wno-unused-parameter -O2 -std=gnu11 \
              -mword-relocations -fomit-frame-pointer -ffunction-sections $(ARCH) \
              $(CTR_I18N_INCLUDES) -I$(BUILD) -I$(LIBCTRU)/include -I$(SOURCES) -Ithird_party/quirc -D__3DS__
QUIRC_CFLAGS := $(CFLAGS) -Wno-sign-compare -Wno-maybe-uninitialized -Wno-old-style-declaration -Wno-type-limits
LDFLAGS    := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(BUILD)/$(TARGET).map
LIBS       := -L$(LIBCTRU)/lib -lcitro2d -lcitro3d -lctru -lm

CFILES        := $(wildcard $(SOURCES)/*.c)
OFILES        := $(patsubst $(SOURCES)/%.c,$(BUILD)/%.o,$(CFILES))
QUIRC_SRCS    := $(wildcard third_party/quirc/*.c)
QUIRC_OBJS    := $(patsubst third_party/quirc/%.c,$(BUILD)/quirc_%.o,$(QUIRC_SRCS))
I18N_LIB_OBJS := $(patsubst %.c,$(BUILD)/i18n_%.o,$(notdir $(CTR_I18N_SRCS)))
I18N_DATA_OBJ := $(BUILD)/app_i18n_data.o
ALL_OBJS      := $(OFILES) $(QUIRC_OBJS) $(I18N_LIB_OBJS) $(I18N_DATA_OBJ)
ROMFS_FILES   := $(shell find $(ROMFS) -type f 2>/dev/null)

vpath %.c $(sort $(dir $(CTR_I18N_SRCS)))

ICON_SRC   := $(firstword $(wildcard $(ROMFS)/icon.png icon.png $(LIBCTRU)/default_icon.png))
RSF_FILE   := app.rsf
BANNERTOOL := $(shell command -v bannertool 2>/dev/null || find /opt/devkitpro -name bannertool -type f 2>/dev/null | head -n 1)
MAKEROM    := $(shell command -v makerom 2>/dev/null || find /opt/devkitpro -name makerom -type f 2>/dev/null | head -n 1)

.PHONY: all 3dsx cia pocklet test-host font check-i18n clean

all: $(OUTPUT)/$(TARGET).3dsx cia

3dsx: $(OUTPUT)/$(TARGET).3dsx

$(eval $(call ctr_i18n_codegen,locales,$(I18N_IDS_H),$(I18N_DATA_C),STR_,en zh-CN zh-TW ja,g_app_i18n_table))

check-i18n:
	$(CTR_I18N_PYTHON) $(CTR_I18N_GEN) --locales-dir locales --check

font:
	$(CTR_I18N_PYTHON) tools/build_font.py --locales-dir locales --gen-i18n $(CTR_I18N_GEN) --build-dir $(BUILD) --out $(ROMFS)/fonts/ui.bcfnt

# ----------------------------------------------------------------------------
# Host C11 Unit Tests (portable logic: slot struct, CRC, PBKDF2, WPS PMK, QR)
# ----------------------------------------------------------------------------
HOST_CC      ?= gcc
HOST_CFLAGS  := -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Werror \
                $(CTR_I18N_INCLUDES) -I$(BUILD) -I$(SOURCES) -Ithird_party/quirc
HOST_QUIRC_F := -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
                -Wno-maybe-uninitialized -Wno-old-style-declaration -Wno-type-limits -Ithird_party/quirc
HOST_SRCS    := tests/test_host.c $(SOURCES)/pbkdf2.c $(SOURCES)/profiles.c \
                $(SOURCES)/wifi_cfg.c $(SOURCES)/qr_wifi.c $(SOURCES)/net_probe.c \
                $(SOURCES)/cJSON.c $(CTR_I18N_DIR)/src/core/ctr_i18n.c $(I18N_DATA_C)
HOST_QUIRC_O := $(patsubst third_party/quirc/%.c,$(BUILD)/host_quirc_%.o,$(QUIRC_SRCS))

$(BUILD)/host_quirc_%.o: third_party/quirc/%.c | $(BUILD)
	$(HOST_CC) $(HOST_QUIRC_F) -c $< -o $@

$(BUILD)/test_host: $(HOST_SRCS) $(I18N_IDS_H) $(HOST_QUIRC_O) | $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) $(HOST_SRCS) $(HOST_QUIRC_O) -lm -o $@

test-host: $(BUILD)/test_host
	./$(BUILD)/test_host

# ----------------------------------------------------------------------------
# Pocklet System Applet Build (.cxi -> .pocklet package + schema/hash verify)
# ----------------------------------------------------------------------------
POCKLET_ROOT       ?= /home/Pocklet
POCKLET_BUILD      := $(BUILD)/pocklet
POCKLET_RSF        := $(POCKLET_ROOT)/rsf/pocklet_base.rsf
POCKLET_LIB        := $(POCKLET_ROOT)/sdk/lib/libpocklet.a
POCKLET_MANIFEST   := pocklet/manifest.json
POCKLET_CFLAGS     := $(CFLAGS) -DPOCKLET_APPLET -I$(POCKLET_ROOT)/sdk/include -fdata-sections
POCKLET_QUIRC_CF   := $(QUIRC_CFLAGS) -DPOCKLET_APPLET -fdata-sections
POCKLET_WRAP_FLAGS := \
	-Wl,--wrap=aptSendCommand \
	-Wl,--wrap=aptInit \
	-Wl,--wrap=aptExit \
	-Wl,--wrap=aptMainLoop \
	-Wl,--wrap=aptLaunchLibraryApplet \
	-Wl,--wrap=aptSetMessageCallback \
	-Wl,--wrap=aptHook \
	-Wl,--wrap=aptUnhook \
	-Wl,--wrap=aptIsActive \
	-Wl,--wrap=aptShouldClose \
	-Wl,--wrap=aptSetSleepAllowed \
	-Wl,--wrap=aptIsSleepAllowed \
	-Wl,--wrap=aptHandleSleep \
	-Wl,--wrap=aptIsHomeAllowed \
	-Wl,--wrap=aptSetHomeAllowed \
	-Wl,--wrap=BufInfo_Add \
	-Wl,--wrap=gfxExit \
	-Wl,--wrap=gspInit \
	-Wl,--wrap=svcSendSyncRequest
POCKLET_FORCE_SYMS := -Wl,-u,__appInit -Wl,-u,__appExit -Wl,-u,__system_allocateHeaps
POCKLET_LDFLAGS    := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(POCKLET_BUILD)/$(TARGET).map \
                      -Wl,--gc-sections $(POCKLET_FORCE_SYMS) $(POCKLET_WRAP_FLAGS)
POCKLET_LIBS       := -L$(LIBCTRU)/lib -Wl,--start-group $(POCKLET_LIB) -lcitro2d -lcitro3d -lctru -Wl,--end-group -lm

POCKLET_OFILES     := $(patsubst $(SOURCES)/%.c,$(POCKLET_BUILD)/%.o,$(CFILES))
POCKLET_QUIRC_OBJS := $(patsubst third_party/quirc/%.c,$(POCKLET_BUILD)/quirc_%.o,$(QUIRC_SRCS))
POCKLET_I18N_OBJS  := $(patsubst %.c,$(POCKLET_BUILD)/i18n_%.o,$(notdir $(CTR_I18N_SRCS)))
POCKLET_DATA_OBJ   := $(POCKLET_BUILD)/app_i18n_data.o
POCKLET_ALL_OBJS   := $(POCKLET_OFILES) $(POCKLET_QUIRC_OBJS) $(POCKLET_I18N_OBJS) $(POCKLET_DATA_OBJ)

$(POCKLET_BUILD):
	@mkdir -p $(POCKLET_BUILD)

$(POCKLET_BUILD)/%.o: $(SOURCES)/%.c $(I18N_IDS_H) | $(POCKLET_BUILD)
	$(CC) $(POCKLET_CFLAGS) -c $< -o $@

$(POCKLET_BUILD)/quirc_%.o: third_party/quirc/%.c | $(POCKLET_BUILD)
	$(CC) $(POCKLET_QUIRC_CF) -c $< -o $@

$(POCKLET_BUILD)/i18n_%.o: %.c | $(POCKLET_BUILD)
	$(CC) $(POCKLET_CFLAGS) -c $< -o $@

$(POCKLET_DATA_OBJ): $(I18N_DATA_C) | $(POCKLET_BUILD)
	$(CC) $(POCKLET_CFLAGS) -c $< -o $@

$(POCKLET_BUILD)/$(TARGET).elf: $(POCKLET_ALL_OBJS)
	@if [ ! -f "$(POCKLET_LIB)" ]; then $(MAKE) -C "$(POCKLET_ROOT)/sdk"; fi
	$(CC) $(POCKLET_LDFLAGS) $(POCKLET_ALL_OBJS) $(POCKLET_LIBS) -o $@

$(POCKLET_BUILD)/$(TARGET).cxi: $(POCKLET_BUILD)/$(TARGET).elf $(POCKLET_RSF)
	@if [ -z "$(strip $(MAKEROM))" ]; then echo "[ERR] makerom required for pocklet target"; exit 1; fi
	$(MAKEROM) -f ncch -rsf $(POCKLET_RSF) -elf $(POCKLET_BUILD)/$(TARGET).elf -o $@

pocklet: $(POCKLET_BUILD)/$(TARGET).cxi $(POCKLET_MANIFEST) | $(OUTPUT)
	@ICON_OPT=""; \
	if [ -f "icon.png" ]; then ICON_OPT="--icon-png icon.png"; fi; \
	$(CTR_I18N_PYTHON) $(POCKLET_ROOT)/tools/pack_pocklet.py \
		--cxi $(POCKLET_BUILD)/$(TARGET).cxi \
		--manifest $(POCKLET_MANIFEST) $$ICON_OPT \
		--out $(OUTPUT)/$(TARGET).pocklet
	$(CTR_I18N_PYTHON) $(POCKLET_ROOT)/tools/pack_pocklet.py --verify $(OUTPUT)/$(TARGET).pocklet
	@echo "[OK] Built $(OUTPUT)/$(TARGET).pocklet"

$(BUILD):
	@mkdir -p $(BUILD)

$(OUTPUT):
	@mkdir -p $(OUTPUT)

$(BUILD)/%.o: $(SOURCES)/%.c $(I18N_IDS_H) | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/quirc_%.o: third_party/quirc/%.c | $(BUILD)
	$(CC) $(QUIRC_CFLAGS) -c $< -o $@

$(BUILD)/i18n_%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(I18N_DATA_OBJ): $(I18N_DATA_C) | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(ALL_OBJS)
	$(CC) $(LDFLAGS) $(ALL_OBJS) $(LIBS) -o $@

$(BUILD)/$(TARGET).smdh: | $(BUILD)
	@if [ -n "$(ICON_SRC)" ] && [ -f "$(ICON_SRC)" ]; then \
		smdhtool --create "$(APP_TITLE)" "$(APP_DESC)" "$(APP_AUTHOR)" "$(ICON_SRC)" $@; \
	else \
		python3 -c 'import struct,zlib; w,h=48,48; raw=b"".join(b"\x00"+b"\x1e\x60\x91\xff"*w for _ in range(h)); idat=zlib.compress(raw); png=b"\x89PNG\r\n\x1a\n"+struct.pack(">I4sIIBBBBB",13,b"IHDR",w,h,8,6,0,0,0)+struct.pack(">I",zlib.crc32(b"IHDR"+struct.pack(">IIBBBBB",w,h,8,6,0,0,0))&0xffffffff)+struct.pack(">I4s",len(idat),b"IDAT")+idat+struct.pack(">I",zlib.crc32(b"IDAT"+idat)&0xffffffff)+struct.pack(">I4sI",0,b"IEND",zlib.crc32(b"IEND")&0xffffffff); open("$(BUILD)/fallback_icon.png","wb").write(png)'; \
		smdhtool --create "$(APP_TITLE)" "$(APP_DESC)" "$(APP_AUTHOR)" "$(BUILD)/fallback_icon.png" $@; \
	fi

$(OUTPUT)/$(TARGET).3dsx: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).smdh $(ROMFS_FILES) | $(OUTPUT)
	@if [ -d "$(ROMFS)" ] && [ -n "$$(ls -A $(ROMFS) 2>/dev/null)" ]; then \
		3dsxtool $< $@ --smdh=$(BUILD)/$(TARGET).smdh --romfs=$(ROMFS); \
	else \
		3dsxtool $< $@ --smdh=$(BUILD)/$(TARGET).smdh; \
	fi
	@echo "[OK] Built $@"

cia: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).smdh $(ROMFS_FILES) | $(OUTPUT)
ifneq ($(strip $(MAKEROM)),)
	@BANNER_OPT=""; \
	if [ -n "$(BANNERTOOL)" ] && [ -f banner.png ]; then \
		python3 -c 'import wave; w=wave.open("$(BUILD)/silent.wav","wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050); w.writeframes(b"\x00\x00"*2205); w.close()'; \
		$(BANNERTOOL) makebanner -i banner.png -a $(BUILD)/silent.wav -o $(BUILD)/banner.bnr && BANNER_OPT="-banner $(BUILD)/banner.bnr"; \
	fi; \
	$(MAKEROM) -f cia -o $(OUTPUT)/$(TARGET).cia -elf $(BUILD)/$(TARGET).elf -rsf $(RSF_FILE) \
	           -target t -exefslogo -icon $(BUILD)/$(TARGET).smdh $$BANNER_OPT \
	           && echo "[OK] Built $(OUTPUT)/$(TARGET).cia"
else
	@echo "[INFO] makerom not found in PATH; skipping .cia packaging (install makerom to build .cia)."
endif

clean:
	rm -rf $(BUILD) $(OUTPUT)
