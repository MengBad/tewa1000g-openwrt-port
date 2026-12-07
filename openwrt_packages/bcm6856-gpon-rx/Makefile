#
# Copyright (C) 2026 TEWA-1000G mainline port
#
# This is free software, licensed under the GNU General Public License v2.
#

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=bcm6856-gpon-rx
PKG_RELEASE:=2
PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=TEWA-1000G mainline port

include $(INCLUDE_DIR)/package.mk

define KernelPackage/bcm6856-gpon-rx
  SUBMENU:=Other modules
  TITLE:=BCM6856 GPON Phase-1.6 RX-only monitor (5 hardware TX fuses)
  DEPENDS:=@TARGET_bcm4908
  FILES:=$(PKG_BUILD_DIR)/bcm6856_gpon_rx.ko
  # No AUTOLOAD on purpose: this module is loaded on demand (insmod/modprobe)
  # so it can never interfere with other boot-time functionality.
  KCONFIG:=
endef

define KernelPackage/bcm6856-gpon-rx/description
 Broadcom BCM6856 (TEWA-1000G) GPON Phase-1.6 RX-ONLY driver (v0.3.0).

 The driver asserts a FIVE-layer hardware laser kill-switch as its very
 first hardware write and verifies it by read-back; if verification fails
 the module refuses to load with -EIO.  There is no transmit, ranging,
 serial-number or PLOAM-upload code anywhere in the module.

   FUSE 1  WAN_TOP FORCE_LBE      @0x82db209c  forced low, LBE value 0
   FUSE 2  GPON MAC TEN           @0x82db0004  TXEN and MISCTXEN cleared
   FUSE 3  WAN_TOP GEARBOX_0      @0x82db2004  TXPG + TXFIFO held in reset
   FUSE 4  WAN_TOP EARLY_TXEN_CFG @0x82db2030  EARLY_TXEN_BYPASS bit26 set
   FUSE 5  WAN_TOP MISC_2         @0x82db2048  PMD_LN_TX_H_PWRDN bit7 = 1
                                               PMD_TX_DISABLE    bit9 = 1
                                               PMD_LN_RX_H_PWRDN bit8 = 0
           GPON MISCAC2           @0x82db00e0  PLOAMU bit0 = 0
   EXTRA   WAN_TOP MISC_3         @0x82db204c  LASER_OE bit7 = 0

 Register offsets were re-derived from gponstack.ko's ru_reg_rec.addr
 field (byte offset) rather than ru_reg_rec.index (sequence number), so
 every access is a 4-byte aligned readl()/writel().

 Phase 1.6 adds a safe RX-only 2.488G SerDes bring-up (init_serdes=1) that
 powers down the TX lane and never touches the vendor's unconfirmed
 writePONSerdesReg transport, and it re-asserts the fuses on exit.

 Exposes read-only debugfs nodes under /sys/kernel/debug/bcm6856_gpon_rx/:
 status, regs, rx_sync, ploamd, bwmap, optical (SFF-8472 A2h DOM read over
 raw I2C, graceful N/A), and a write-'1'-only tx_killswitch.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/* $(PKG_BUILD_DIR)/
endef

define Build/Compile
	+$(KERNEL_MAKE) M=$(PKG_BUILD_DIR) modules
endef

define Build/InstallDev
endef

$(eval $(call KernelPackage,bcm6856-gpon-rx))
