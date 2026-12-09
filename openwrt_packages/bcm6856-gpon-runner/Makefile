#
# Copyright (C) 2026 TEWA-1000G mainline port
#
# This is free software, licensed under the GNU General Public License v2.
#

include $(TOPDIR)/rules.mk
include $(INCLUDE_DIR)/kernel.mk

PKG_NAME:=bcm6856-gpon-runner
PKG_RELEASE:=2
PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=TEWA-1000G mainline port

include $(INCLUDE_DIR)/package.mk

define KernelPackage/bcm6856-gpon-runner
  SUBMENU:=Other modules
  TITLE:=BCM6856 GPON M2 Runner microcode loader + GEM observability skeleton (r2: + reset gate)
  DEPENDS:=@TARGET_bcm4908
  FILES:=$(PKG_BUILD_DIR)/bcm6856_gpon_runner.ko
  # NO AUTOLOAD ON PURPOSE (the exact opposite of bcm6856-gpon-rx).
  # This module programs Runner SRAM, and the Runner cores are the RDP data
  # path that the working eth0 XRDP driver rides on.  Loading it at boot would
  # put an unrequested write into a live data path, so it is strictly manual:
  #
  #   insmod bcm6856_gpon_runner.ko                     # fuses only, no SRAM
  #   insmod bcm6856_gpon_runner.ko runner_load=1       # core 0 only
  #   insmod bcm6856_gpon_runner.ko runner_load=1 runner_core_mask=0xff
  #
  # A bare insmod still runs killswitch_assert() as probe()'s first hardware
  # write, so manual loading tightens the laser state and never loosens it.
  KCONFIG:=
endef

define KernelPackage/bcm6856-gpon-runner/description
 Broadcom BCM6856 (TEWA-1000G) GPON milestone M2 offline software
 foundation (v0.1.0).

 Part A -- Runner PON microcode loader.
   Seven distinct instruction images and seven prediction tables are
   programmed into the eight Runner cores through the vendor's
   NON-IDENTITY core map, reimplemented from rdpa.ko:

     rdp_core_to_image_map = { 0, 3, 2, 1, 4, 5, 6, 6 }

     INST = 0x82c10000 + 0x20000 * i   32768 B, 8 B granularity,
                                       rev32 inside each 32-bit lane
     PRED = 0x82c1c000 + 0x20000 * i    2048 B, u16 -> u32 = h << 16

   Microcode is NEVER shipped in this repository.  Images are requested
   from the kernel firmware loader as bcm6856_pon_fw_N.bin (32768 B) and
   bcm6856_pon_predict_N.bin (1024 B) under /lib/firmware, with a brcm/
   fallback prefix.  A missing image prints the reason and returns
   -ENOENT for that core; the module stays loaded and never Oopses.

 Part B -- GEM data plane observability skeleton.
   Registers pon0, an Ethernet-shaped netdev whose TX queue is stopped for
   its entire lifetime, with a drop-only ndo_start_xmit() stub.  There is
   no descriptor ring, no GEM header builder, no T-CONT / DBA grant
   handling and no transmit MMIO.  debugfs mirrors the GPON RX PM counters
   (GEMFRAG / ETHPACK / ETHFRAG / ETHBYTECNT / BW_CNT) read-only.

 Hard safety contract (identical paradigm to bcm6856-gpon-rx v0.4.0):
   * probe()'s FIRST hardware write is killswitch_assert(), which asserts
     and read-back verifies the FIVE-layer TX laser kill-switch.  On
     failure probe() returns -EIO and the module refuses to load.
   * No AUTOLOAD, and module_param(runner_load, int, 0444) defaults to 0,
     so nothing is programmed unless an operator asks for it.
   * dry_run defaults to 0; dry_run=1 makes every MMIO write a no-op.
   * runner_core_mask defaults to 0x01 (core 0 only) to keep the blast
     radius on a live RDP data path minimal.
   * The Runner CPU wakeup register (RNR_REGS[core] + 0x4) is read-only
     here; arming a Runner thread is an M6 decision, not M2.
   * Every programming pass re-runs killswitch_assert(), and remove()
     re-asserts the fuses.

 debugfs /sys/kernel/debug/bcm6856_gpon_runner/:
   status (0444), killswitch (0444), runner (0444), gem (0444),
   tx_killswitch (0644, the only accepted write is '1' = re-fuse).

 Ships /usr/bin/gpon-runner-watch, a read-only snapshot / live view.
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

define KernelPackage/bcm6856-gpon-runner/install
	$(INSTALL_DIR) $(1)/usr/bin
	$(INSTALL_BIN) ./files/gpon-runner-watch $(1)/usr/bin/gpon-runner-watch
endef

$(eval $(call KernelPackage,bcm6856-gpon-runner))
