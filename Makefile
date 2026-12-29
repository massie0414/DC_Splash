.DEFAULT_GOAL := all

ifndef KOS_BASE
$(error KOS_BASE is not set. Run build.ps1 or use DreamSDK Shell)
endif

NAME := dc_splash
TARGET := build/$(NAME).elf
OBJS := build/main.o build/splash.o build/water.o build/texture.o build/hud.o
# -ffast-math lets GCC use SH-4 FSRRA (1/sqrt) and FSCA (sin/cos).
CFLAGS += -std=gnu17 -O3 -ffast-math -Wall -Wextra -Werror -MMD -MP

include $(KOS_BASE)/Makefile.rules

.PHONY: all cdi clean run
all: $(TARGET) build/$(NAME).bin build/1ST_READ.BIN

build:
	mkdir -p $@

build/%.o: src/%.c | build
	kos-cc $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	kos-cc -o $@ $(OBJS) -Wl,-Map,build/$(NAME).map -lm

build/1ST_READ.BIN: build/$(NAME).bin
	$(KOS_BASE)/utils/scramble/scramble $< $@

build/IP.BIN: disc/ip.txt | build
	$(KOS_BASE)/utils/makeip/makeip -f $< $@

build/disc/1ST_READ.BIN: build/1ST_READ.BIN
	mkdir -p build/disc
	cp $< $@

build/$(NAME).iso: build/disc/1ST_READ.BIN build/IP.BIN
	mkisofs -C 0,11702 -V DC_SPLASH -G build/IP.BIN -J -l -r -o $@ build/disc

build/$(NAME).cdi: build/$(NAME).iso
	cdi4dc $< $@

cdi: all build/$(NAME).cdi

run: $(TARGET)
	$(KOS_LOADER) $(TARGET)

clean:
	$(RM) -r build/*.o build/*.d build/*.elf build/*.bin build/*.BIN build/*.map build/*.iso build/*.cdi build/disc

-include $(OBJS:.o=.d)
