# SPDX-License-Identifier: GPL-2.0-only
# External module build for bcm6856_gpon_rx.ko (BCM6856 GPON Phase-1 RX-only)
#
# Build on PVE CT210 with the OpenWrt 6.12.120 kernel tree:
#   make -j4 -C <KDIR> M=$(pwd) ARCH=arm64 \
#        CROSS_COMPILE=<path>/aarch64-openwrt-linux-musl- modules
#
# KDIR default below is the CT210 in-container path.

obj-m += bcm6856_gpon_rx.o

KDIR ?= /root/work/openwrt-25.12/build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=arm64 modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=arm64 clean

.PHONY: all clean
