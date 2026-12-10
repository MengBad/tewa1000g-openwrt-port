[LOCAL] D:\UserData\666\tewa1000g-openwrt-port\releases\openwrt-25.12-tewa1000g\openwrt-bcm4908-generic-tianyi_tewa-1000g-cfe.ubi.bin size=13107200 sha=1b8fe837962c5debc173f7b858cef18bed9e073ccb9f6e2870ef3207c285b128
[IMAGE] D:\UserData\666\mainline_6.12\openwrt_initramfs\Image.v200
[POWER] cycle -> CFE (zero BREAK)
  ty #1 @2.4s
  CFE @4.0s
[TFTP] RRQ Image.v200 (27817992 B)
[TFTP] DONE Image.v200 (27817992 B, 54333 blocks)
[CFE] loadb -> OK
[TFTP] RRQ bcm6856-tewa-1000g.dtb (7166 B)
[TFTP] DONE bcm6856-tewa-1000g.dtb (7166 B, 14 blocks)
[CFE] loadb -> OK
[TFTP] RRQ u-boot-512M-0x10000000.bin (483032 B)
[TFTP] DONE u-boot-512M-0x10000000.bin (483032 B, 944 blocks)
[CFE] loadb -> OK
[booti] launched
[EXC] RuntimeError('SSH never stable')
[SERIAL TAIL] 000000)
[   22.357766] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot03 empty (raw 00000000 00000000 00000000 00000000)
[   22.369180] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot04 empty (raw 00000000 00000000 00000000 00000000)
[   22.380577] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot05 empty (raw 00000000 00000000 00000000 00000000)
[   22.391986] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot06 empty (raw 00000000 00000000 00000000 00000000)
[   22.403390] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot07 empty (raw 00000000 00000000 00000000 00000000)
[   22.414819] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO done: slots_with_data=0/64 -> FIFO empty; delivery path is still the CPU RX ring
[   22.428446] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000
[   22.442618] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
[   22.456787] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else
[   22.983084] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.10 SWEEP: no OWN position moved GTPKT on any of the 8 slots; the CPU-TX thread is not polling this ring
[   22.998812] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v2.0.0, BE descriptors, SBPM TX, xrdp_debug=0)
[   23.009340] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 37 truly empty (w1=00000000 w2=00000000 plen=0) -- retired preserving rest
[   23.025572] br-lan: port 1(eth0) entered blocking state
[   23.032547] br-lan: port 1(eth0) entered disabled state
[   23.039544] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered allmulticast mode
[   23.048635] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered promiscuous mode
[   23.059799] br-lan: port 1(eth0) entered blocking state
[   23.064931] br-lan: port 1(eth0) entered forwarding state
[   24.028455] b43-phy1: Loading firmware version 784.2 (2012-08-15 21:35:19)
[   24.361341] br-lan: port 2(phy1-ap0) entered blocking state
[   24.366822] br-lan: port 2(phy1-ap0) entered disabled state
[   24.372445] b43 bcma1:1 phy1-ap0: entered allmulticast mode
[   24.378098] b43 bcma1:1 phy1-ap0: entered promiscuous mode
