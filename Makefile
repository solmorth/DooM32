TC ?= $(HOME)/DM32-nxdn-p25/toolchain/bin/csky-elf-
LCD := RadioFoundry/drivers/display/st7789
WAD := freedoom/freedoom1.wad
# CPU clock: 112 (default), 84 or 24 MHz; 168 hangs on the tested radio
MHZ ?= 112
CFLAGS := -mcpu=ck803s -mlittle-endian -msoft-float -O2 -ffreestanding -fno-builtin -fno-pic -fno-tree-loop-distribute-patterns \
	-Wall -Wextra -I$(LCD) -IRadioFoundry/platform/hrc7000 -Ibuild
SRC := fd/main.c fd/game.c fd/sound.c fd/hw.c $(LCD)/st7789.c
BIN := build/doom$(MHZ).bin

$(BIN): start.S ram.ld fd/*.c fd/*.h build/assets.h
	$(TC)gcc $(CFLAGS) -DCPU_MHZ=$(MHZ) -nostdlib -T ram.ld start.S $(SRC) -lgcc -o $(BIN:.bin=.elf)
	$(TC)objcopy -O binary $(BIN:.bin=.elf) $@
	$(TC)size $(BIN:.bin=.elf)

build/assets.h: fd/wad2c.py $(WAD)
	mkdir -p build
	python3 -I fd/wad2c.py $(WAD) $@

$(WAD):
	mkdir -p freedoom build
	curl -sSL --fail -o build/freedoom.zip https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip
	unzip -j -o build/freedoom.zip '*freedoom1.wad' '*COPYING*' -d freedoom
	rm build/freedoom.zip
	touch $@

test: $(BIN)
	gcc -O1 -g -fsanitize=address,undefined -fno-sanitize-recover -Wall -Wextra -Ibuild fd/host.c -o build/host
	build/host build
	PYTHONDONTWRITEBYTECODE=1 ./load.py --self-test $(BIN)

run: $(BIN)
	PYTHONDONTWRITEBYTECODE=1 ./load.py $(PORT) $(BIN)

clean:
	rm -rf build
.PHONY: test run clean
