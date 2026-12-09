[LOCAL] D:\UserData\666\mainline_6.12\openwrt_initramfs\squashfs.ubi.bin.v112 size=13107200 sha=ec4727487ea3c0c41f16ae08a7a2d18f3bca4691c5e947a08bec1e032af98542
[POWER] cycle -> CFE (zero BREAK)
  ty #1 @2.4s
  CFE @4.0s
[TFTP] RRQ Image.v112 (27817992 B)
[TFTP] DONE Image.v112 (27817992 B, 54333 blocks)
[CFE] loadb -> OK
[TFTP] RRQ bcm6856-tewa-1000g.dtb (7166 B)
[TFTP] DONE bcm6856-tewa-1000g.dtb (7166 B, 14 blocks)
[CFE] loadb -> OK
[TFTP] RRQ u-boot-512M-0x10000000.bin (483032 B)
[TFTP] DONE u-boot-512M-0x10000000.bin (483032 B, 944 blocks)
[CFE] loadb -> OK
[booti] launched
  ssh ok x1 115.52 219.4
  ssh ok x2 117.64 223.6
  ssh ok x3 119.76 227.8
[SSH] STABLE x3
[VER] Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[EXC] RuntimeError("wrong driver version: Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.")
[SERIAL TAIL] isterdevice Successfully registered dev wl0 ifidx 0 wfd_idx 0
wl0: Broadcom BCM4360 802.11 Wireless Controller 7.14.170.34.cpe5.02L.05DW1.0-kdb
dgasp: kerSysRegisterDyingGaspHandler: wl0 registered 
wl 0001:01:00.0: enabling device (0000 -> 0002)
wl: passivemode=1
wl1: creating kthread wl1-kthrd
initvars_cis_pci: Not CIS format
Neither SPROM nor OTP has valid image
wl:srom/otp not programmed, using main memory mapped srom info(wombo board)
wl: pszBoardId: TY968560D9CT, ucHwBoardId: 0x1f, FEM BoardId: RTC5638H
wl: ID=pci/1/1/0/
wl: BoardId: _TY968560D9CT_RTC5638H, chipId: a8d1
pcid:0
wl: ready to read file: /etc/wlan/bcm43217_TY968560D9CT_RTC5638H_map.bin 
wl: ID=pci/1/1/0/
wl: BoardId: _TY968560D9CT, chipId: a8d1
pcid:0
wl: ready to read file: /etc/wlan/bcm43217_TY968560D9CT_map.bin 
wl: loading /etc/wlan/bcm43217_TY968560D9CT_map.bin
srom rev:8
wl: reading /etc/wlan/bcm43217_nvramvars.bin
Apply NVRAMVARS:/etc/wlan/bcm43217_nvramvars.bin
wl1: allocskbmode=1 currallocskbsz=2300
Creating CPU ring for queue number 10 with 1024 packets descriptor=0xffffffbffc5127b0, size_of_entry 16
Done initializing Ring 10 Base=0xffffffc016bc0000 num of entries= 1024 RDD Base=16bc0000 descriptor=0xffffffbffc5127b0
Creating CPU ring for queue number 11 with 1024 packets descriptor=0xffffffbffc512828, size_of_entry 16
Done initializing Ring 11 Base=0xffffffc016bc8000 num of entries= 1024 RDD Base=16bc8000 descriptor=0xffffffbffc512828
[1m[34m wfd_bind: Dev wl%d wfd_idx 1 wl_radio_idx 1 Type skb configured WFD thread wfd1-thrd minQId/maxQId (0/1), status (0) qmask 0x3[0m
Instantiating WFD 1 thread
wfd_registerdevice Successfully registered dev wl1 ifidx 0 wfd_idx 1
wl1: Broadcom BCM43227 802.11 Wireless Controller 7.14.170.34.cpe5.02L.05DW1.0-kdb
dgasp: kerSysRegisterDyingGaspHandler: wl1 registered 
wlct: wlct_proc_init wl1 ffffffc01715e000 wl0 ffffffc019f29800 successfully
wlct:Initializing wlct netlink
wlct Module loaded successfully 
wlct: creating kthread wlct_kthrd
wlct: wlct_module_init ret 0
device wl0 entered promiscuous mode
br0: port 5(wl0) entered forwarding state
br0: port 5(wl0) entered forwarding state
IPv6: ADDRCONF(NETDEV_CHANGE): br0: link becomes ready
gaddr_data=00:00:00:00:00:00:00:00
device wl1 entered promiscuous mode
br0: port 6(wl1) entered forwarding state
br0: port 6(wl1) entered forwarding state
eth0 EGPHY:GMII:0x1 - Link Up 100 Mbps Full duplex
IPv6: ADDRCONF(NETDEV_CHANGE): eth0: link becomes ready
