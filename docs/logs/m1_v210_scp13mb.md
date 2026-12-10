[LOCAL] UBI size=13107200 sha=1b8fe837962c5debc173f7b858cef18bed9e073ccb9f6e2870ef3207c285b128
[IMAGE] Image.v210 sha=048c95c1dd6dfbf84df5800f81e62669cd51efe6fa120bbd6d811794ca372423
[POWER] cycle -> CFE (zero BREAK)
  ty #1 @2.5s
  CFE @4.1s
[TFTP] RRQ Image.v210 (28080136 B)
[TFTP] DONE Image.v210 (28080136 B, 54845 blocks)
[CFE] loadb -> OK
[TFTP] RRQ bcm6856-tewa-1000g.dtb (7166 B)
[TFTP] DONE bcm6856-tewa-1000g.dtb (7166 B, 14 blocks)
[CFE] loadb -> OK
[TFTP] RRQ u-boot-512M-0x10000000.bin (483032 B)
[TFTP] DONE u-boot-512M-0x10000000.bin (483032 B, 944 blocks)
[CFE] loadb -> OK
[booti] launched
[SERIAL TAIL] rdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-032: be16 0000 0000 0000  le32 00000000
[   17.997889] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-016: be16 0000 0000 0000  le32 00000000
[   18.008154] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN done entries=1024 candidates=0 (hints only)
[   18.018441] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.20 PROBE feed-hdr@01175a18: w00=011c w02=2180 w06=0100 w08=011c29c0 w0c=0000 w0f=00
[   18.031496] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO hdr @82c00800: 01000030 00000000 00000000 00000000
[   18.042549] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot00 empty (raw 01000030 00000000 00000000 00000000)
[   18.053972] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot01 empty (raw 00000000 00000000 00000000 00000000)
[   18.065393] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot02 empty (raw 00000000 00000000 00000000 00000000)
[   18.076770] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot03 empty (raw 00000000 00000000 00000000 00000000)
[   18.088167] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot04 empty (raw 00000000 00000000 00000000 00000000)
[   18.099573] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot05 empty (raw 00000000 00000000 00000000 00000000)
[   18.110973] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot06 empty (raw 00000000 00000000 00000000 00000000)
[   18.122399] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot07 empty (raw 00000000 00000000 00000000 00000000)
[   18.133828] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO done: slots_with_data=0/64 -> FIFO empty; delivery path is still the CPU RX ring
[   18.147442] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000
[   18.161635] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
[   18.175789] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else
[   18.702120] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.10 SWEEP: no OWN position moved GTPKT on any of the 8 slots; the CPU-TX thread is not polling this ring
[   18.717846] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v2.1.0, BE descriptors, SBPM TX, xrdp_debug=0)
[   18.728673] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 549 truly empty (w1=00000000 w2=00000000 plen=0) -- retired preserving rest
[   18.744699] br-lan: port 1(eth0) entered blocking state
[   18.751695] br-lan: port 1(eth0) entered disabled state
[   18.758738] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered allmulticast mode
[   18.767872] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered promiscuous mode
[   18.779749] br-lan: port 1(eth0) entered blocking state
[   18.784875] br-lan: port 1(eth0) entered forwarding state
[   19.527959] b43-phy1: Loading firmware version 784.2 (2012-08-15 21:35:19)
[   19.791498] br-lan: port 2(phy1-ap0) entered blocking state
[   19.796978] br-lan: port 2(phy1-ap0) entered disabled state
[   19.802556] b43 bcma1:1 phy1-ap0: entered allmulticast mode
[   19.808181] b43 bcma1:1 phy1-ap0: entered promiscuous mode

[EXC] RuntimeError('SSH never stable')
[SERIAL TAIL] rdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-032: be16 0000 0000 0000  le32 00000000
[   17.997889] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-016: be16 0000 0000 0000  le32 00000000
[   18.008154] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN done entries=1024 candidates=0 (hints only)
[   18.018441] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.20 PROBE feed-hdr@01175a18: w00=011c w02=2180 w06=0100 w08=011c29c0 w0c=0000 w0f=00
[   18.031496] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO hdr @82c00800: 01000030 00000000 00000000 00000000
[   18.042549] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot00 empty (raw 01000030 00000000 00000000 00000000)
[   18.053972] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot01 empty (raw 00000000 00000000 00000000 00000000)
[   18.065393] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot02 empty (raw 00000000 00000000 00000000 00000000)
[   18.076770] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot03 empty (raw 00000000 00000000 00000000 00000000)
[   18.088167] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot04 empty (raw 00000000 00000000 00000000 00000000)
[   18.099573] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot05 empty (raw 00000000 00000000 00000000 00000000)
[   18.110973] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot06 empty (raw 00000000 00000000 00000000 00000000)
[   18.122399] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot07 empty (raw 00000000 00000000 00000000 00000000)
[   18.133828] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO done: slots_with_data=0/64 -> FIFO empty; delivery path is still the CPU RX ring
[   18.147442] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000
[   18.161635] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad
[   18.175789] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else
[   18.702120] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.10 SWEEP: no OWN position moved GTPKT on any of the 8 slots; the CPU-TX thread is not polling this ring
[   18.717846] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v2.1.0, BE descriptors, SBPM TX, xrdp_debug=0)
[   18.728673] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 549 truly empty (w1=00000000 w2=00000000 plen=0) -- retired preserving rest
[   18.744699] br-lan: port 1(eth0) entered blocking state
[   18.751695] br-lan: port 1(eth0) entered disabled state
[   18.758738] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered allmulticast mode
[   18.767872] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered promiscuous mode
[   18.779749] br-lan: port 1(eth0) entered blocking state
[   18.784875] br-lan: port 1(eth0) entered forwarding state
[   19.527959] b43-phy1: Loading firmware version 784.2 (2012-08-15 21:35:19)
[   19.791498] br-lan: port 2(phy1-ap0) entered blocking state
[   19.796978] br-lan: port 2(phy1-ap0) entered disabled state
[   19.802556] b43 bcma1:1 phy1-ap0: entered allmulticast mode
[   19.808181] b43 bcma1:1 phy1-ap0: entered promiscuous mode
