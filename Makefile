# SPDX-License-Identifier: GPL-2.0-only
KDIR ?= /lib/modules/$(shell uname -r)/build
.PHONY: all modules prebuilt clean
all: modules build/cam0-ov13850.dtbo wb-run

modules: | build
	$(MAKE) -C "$(KDIR)" M="$(CURDIR)/src" modules
	cp src/ov13850.ko src/rockchip-isp1.ko build/

build:
	mkdir -p build

build/cam0-ov13850.dtbo: cam0-ov13850.dts | build
	dtc -@ -I dts -O dtb -o $@ $<

wb-run: wb-run.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -Wall -O2 $< -o $@ $(LDFLAGS)

prebuilt: | build
	test "$$(uname -r)" = "6.18.65-current-rockchip64"
	sha256sum -c prebuilt/SHA256SUMS
	tar -xJf prebuilt/6.18.65-current-rockchip64.tar.xz -C build

clean:
	$(MAKE) -C "$(KDIR)" M="$(CURDIR)/src" clean
	$(RM) build/*.ko build/*.dtbo wb-run
