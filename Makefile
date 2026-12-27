export DEVKITPRO ?= /opt/devkitpro
export DEVKITARM ?= $(DEVKITPRO)/devkitARM

TARGET     := 3ds-wifi-manager
BUILD      := build
OUTPUT     := output
SOURCES    := source
ROMFS      := romfs

APP_TITLE  := 3DS Wi-Fi Manager
APP_DESC   := Unlimited UTF-8 Wi-Fi Profile Manager (Slot 3)
APP_AUTHOR := 3ds-homebrew

include $(DEVKITARM)/3ds_rules

LIBCTRU    ?= $(DEVKITPRO)/libctru

ARCH       := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS     := -g -Wall -Wextra -Wno-unused-parameter -O2 -std=gnu11 \
              -mword-relocations -fomit-frame-pointer -ffunction-sections $(ARCH) \
              -I$(LIBCTRU)/include -I$(SOURCES) -D__3DS__
LDFLAGS    := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(BUILD)/$(TARGET).map
LIBS       := -L$(LIBCTRU)/lib -lctru -lm

CFILES     := $(wildcard $(SOURCES)/*.c)
OFILES     := $(patsubst $(SOURCES)/%.c,$(BUILD)/%.o,$(CFILES))

ICON_SRC   := $(firstword $(wildcard $(ROMFS)/icon.png icon.png $(LIBCTRU)/default_icon.png))
RSF_FILE   := app.rsf
BANNERTOOL := $(shell command -v bannertool 2>/dev/null || find /opt/devkitpro -name bannertool -type f 2>/dev/null | head -n 1)
MAKEROM    := $(shell command -v makerom 2>/dev/null || find /opt/devkitpro -name makerom -type f 2>/dev/null | head -n 1)

.PHONY: all 3dsx cia clean

all: $(OUTPUT)/$(TARGET).3dsx cia

3dsx: $(OUTPUT)/$(TARGET).3dsx

$(BUILD):
	@mkdir -p $(BUILD) $(OUTPUT)

$(BUILD)/%.o: $(SOURCES)/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OFILES)
	$(CC) $(LDFLAGS) $(OFILES) $(LIBS) -o $@

$(BUILD)/$(TARGET).smdh: | $(BUILD)
	@if [ -n "$(ICON_SRC)" ] && [ -f "$(ICON_SRC)" ]; then \
		smdhtool --create "$(APP_TITLE)" "$(APP_DESC)" "$(APP_AUTHOR)" "$(ICON_SRC)" $@; \
	else \
		python3 -c 'import struct,zlib; w,h=48,48; raw=b"".join(b"\x00"+b"\x1e\x60\x91\xff"*w for _ in range(h)); idat=zlib.compress(raw); png=b"\x89PNG\r\n\x1a\n"+struct.pack(">I4sIIBBBBB",13,b"IHDR",w,h,8,6,0,0,0)+struct.pack(">I",zlib.crc32(b"IHDR"+struct.pack(">IIBBBBB",w,h,8,6,0,0,0))&0xffffffff)+struct.pack(">I4s",len(idat),b"IDAT")+idat+struct.pack(">I",zlib.crc32(b"IDAT"+idat)&0xffffffff)+struct.pack(">I4sI",0,b"IEND",zlib.crc32(b"IEND")&0xffffffff); open("$(BUILD)/fallback_icon.png","wb").write(png)'; \
		smdhtool --create "$(APP_TITLE)" "$(APP_DESC)" "$(APP_AUTHOR)" "$(BUILD)/fallback_icon.png" $@; \
	fi

$(OUTPUT)/$(TARGET).3dsx: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).smdh
	@if [ -d "$(ROMFS)" ] && [ -n "$$(ls -A $(ROMFS) 2>/dev/null)" ]; then \
		3dsxtool $< $@ --smdh=$(BUILD)/$(TARGET).smdh --romfs=$(ROMFS); \
	else \
		3dsxtool $< $@ --smdh=$(BUILD)/$(TARGET).smdh; \
	fi
	@echo "[OK] Built $@"

cia: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).smdh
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
