[LOCAL] D:\UserData\666\mainline_6.12\openwrt_initramfs\squashfs.ubi.bin.v110 size=13107200 sha=75b25e8749304bac1c8c89ec0ca733db8ede730e9f8819ed055ca9d80796db71
[POWER] cycle -> CFE (zero BREAK)
  ty #1 @2.4s
  CFE @3.9s
[TFTP] RRQ Image.v110 (27817992 B)
[TFTP] DONE Image.v110 (27817992 B, 54333 blocks)
[CFE] loadb -> OK
[TFTP] RRQ bcm6856-tewa-1000g.dtb (7166 B)
[TFTP] DONE bcm6856-tewa-1000g.dtb (7166 B, 14 blocks)
[CFE] loadb -> OK
[TFTP] RRQ u-boot-512M-0x10000000.bin (483032 B)
[TFTP] DONE u-boot-512M-0x10000000.bin (483032 B, 944 blocks)
[CFE] loadb -> OK
[booti] launched
  ssh ok x1 18.55 16.31

  ssh ok x2 20.76 18.52

  ssh ok x3 22.96 20.66

[SSH] STABLE x3
[VER] [   16.539600] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v1.0.10, BE descriptors, SBPM TX, xrdp_debug=0)
Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[SETUP] READY
Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[PING] --- 192.168.1.2 ping statistics --- | 3 packets transmitted, 3 packets received, 0% packet loss | round-trip min/avg/max = 0.997/1.507/1.849 ms | ===NETDEV=== |   eth0:   17837     100    0    0    0     0          0         0    18636     112    0    0    0     0       0          0 | Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[SCP] single-shot 13MB MTU=1500
[SCP] rc=1 elapsed=19.3s
[SCP-OUT] Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
client_loop: send disconnect: Connection reset
D:/UserData/666/mainline_6.12/openwrt_initramfs/squashfs.ubi.bin.v110: Broken pipe
lost connection
[REMOTE] ssh: connect to host 192.168.1.1 port 22: Connection timed out
[DMESG] ssh: connect to host 192.168.1.1 port 22: Connection timed out
[SUMMARY] remote_sha_ok=False elapsed=19.3s scp_rc=1