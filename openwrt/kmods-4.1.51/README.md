# Linux 4.1.51 Out-of-Tree GPL Kernel Modules (TEWA-1000G / BCM6856)

These 33 kernel modules are compiled from official upstream **Linux 4.1.51** GPL-2.0 source (`cdn.kernel.org`) using `hardware/kernel_config.txt` (`# CONFIG_MODVERSIONS is not set`, exact `vermagic=4.1.51 SMP preempt mod_unload aarch64`).

## Included Prebuilt Modules (`prebuilt/`)
- **USB Tethering / Host Networking (5 modules)**:
  `mii.ko`, `usbnet.ko`, `cdc_ether.ko`, `rndis_host.ko`, `cdc_ncm.ko`
- **Netfilter / NAT / `firewall3` (28 modules)**:
  `nf_defrag_ipv4.ko`, `nf_conntrack.ko`, `nf_conntrack_ipv4.ko`, `nf_conntrack_ftp.ko`,
  `nf_nat.ko`, `nf_nat_ipv4.ko`, `nf_nat_masquerade_ipv4.ko`, `nf_nat_redirect.ko`,
  `nf_reject_ipv4.ko`, `nf_log_common.ko`,
  `ip_tables.ko`, `iptable_filter.ko`, `iptable_nat.ko`, `iptable_mangle.ko`, `iptable_raw.ko`,
  `ipt_MASQUERADE.ko`, `ipt_REJECT.ko`,
  `xt_state.ko`, `xt_conntrack.ko`, `xt_tcpudp.ko`, `xt_TCPMSS.ko`, `xt_comment.ko`,
  `xt_limit.ko`, `xt_mac.ko`, `xt_multiport.ko`, `xt_mark.ko`, `xt_nat.ko`, `xt_LOG.ko`

> Note: `x_tables` (`CONFIG_NETFILTER_XTABLES=y`) is built into the stock kernel image, so `x_tables.ko` is intentionally omitted.

## License
Upstream Linux kernel source under GNU General Public License v2.0 (GPL-2.0). Reproducible build scripts are provided in `build_usbnet.sh` and `build_netfilter.sh`.
