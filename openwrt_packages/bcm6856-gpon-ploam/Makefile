#
# Copyright (C) 2026 TEWA-1000G mainline port
#
# This is free software, licensed under the GNU General Public License v2.
#
# bcm6856-gpon-ploam -- M3 userspace PLOAM / OMCI stack for the BCM6856
# (TEWA-1000G) GPON MAC.  Pure userspace, RX-only, no kernel module.
#
# SECURITY MODEL: there is no transmit path.  The three-lock gate in
# src/gpon.h is (1) a compile-time macro GPON_ALLOW_TX that this Makefile
# never defines and exposes no menu option for, (2) the runtime file
# /etc/gpon/tx_authorized that the package never creates, and (3) mode=tx
# plus an explicit --tx-ack token.  Lock 1 alone is sufficient.
#
include $(TOPDIR)/rules.mk

PKG_NAME:=bcm6856-gpon-ploam
PKG_RELEASE:=1
PKG_LICENSE:=GPL-2.0-only
PKG_MAINTAINER:=TEWA-1000G mainline port

include $(INCLUDE_DIR)/package.mk

define Package/bcm6856-gpon-ploam
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=GPON
  TITLE:=BCM6856 GPON M3 PLOAM/OMCI userspace stack (RX-only)
  DEPENDS:=@TARGET_bcm4908 +kmod-bcm6856-gpon-rx
  PKGARCH:=all
endef

define Package/bcm6856-gpon-ploam/description
 M3 userspace GPON stack for the BCM6856 (TEWA-1000G) optical port.

 It drives the G.984.3 activation ladder O1 -> O2 -> O3 -> O4 -> O5 from
 downstream messages only, parses and answers a G.988 baseline OMCI subset
 (ONU Data, T-CONT, GEM Port Network CTP, VLAN Tagging Filter, MAC Bridge
 Port Configuration Data, MIB Upload, Get-All-Alarms), and exposes the
 result through UCI (package "gpon": sn / loid / password / vlan / mode)
 and the gpon-ctl CLI.

 mode defaults to rx_only and that is the only default this package can
 produce.  Any tx mode additionally requires all three locks to be open at
 once: a compile-time GPON_ALLOW_TX macro that the build never defines, a
 runtime /etc/gpon/tx_authorized file that the package never creates, and
 an explicit mode=tx plus --tx-ack token pair.  With lock 1 closed the
 upstream emit body is not compiled into the binary at all.

 Unimplemented managed entities answer with an explicit NOT-IMPLEMENTED /
 not-supported result code and a log line; nothing is dropped silently.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/* $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) -I$(PKG_BUILD_DIR) \
		-o $(PKG_BUILD_DIR)/gpon-ploamd \
		$(PKG_BUILD_DIR)/gpon_ploamd.c \
		$(PKG_BUILD_DIR)/gpon_util.c \
		$(PKG_BUILD_DIR)/gpon_ploam.c \
		$(PKG_BUILD_DIR)/gpon_cfg.c \
		$(PKG_BUILD_DIR)/gpon_sm.c \
		$(PKG_BUILD_DIR)/gpon_omci.c \
		$(TARGET_LDFLAGS)
endef

define Package/bcm6856-gpon-ploam/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/gpon-ploamd $(1)/usr/sbin/gpon-ploamd
	$(INSTALL_DIR) $(1)/usr/bin
	$(INSTALL_BIN) ./files/gpon-ctl $(1)/usr/bin/gpon-ctl
	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/gpon-ploam.init $(1)/etc/init.d/gpon-ploam
	$(INSTALL_DIR) $(1)/etc/config
	$(INSTALL_CONF) ./files/gpon.config $(1)/etc/config/gpon
	$(INSTALL_DIR) $(1)/etc/gpon
	# /etc/gpon/tx_authorized is deliberately NOT installed: lock 2 stays
	# closed until an operator creates the file by hand.
endef

define Package/bcm6856-gpon-ploam/conffiles
/etc/config/gpon
endef

$(eval $(call BuildPackage,bcm6856-gpon-ploam))
