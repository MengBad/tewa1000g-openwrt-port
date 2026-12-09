[LOCAL] D:\UserData\666\mainline_6.12\openwrt_initramfs\squashfs.ubi.bin.v111 size=13107200 sha=8ae89a3a125f606f0e61e94c4e41d1720d8a7afcc387d57239d9f978e0be43eb
[POWER] cycle -> CFE (zero BREAK)
  ty #1 @2.2s
  CFE @3.8s
[TFTP] RRQ Image.v111 (27817992 B)
[TFTP] DONE Image.v111 (27817992 B, 54333 blocks)
[CFE] loadb -> OK
[TFTP] RRQ bcm6856-tewa-1000g.dtb (7166 B)
[TFTP] DONE bcm6856-tewa-1000g.dtb (7166 B, 14 blocks)
[CFE] loadb -> OK
[TFTP] RRQ u-boot-512M-0x10000000.bin (483032 B)
[TFTP] DONE u-boot-512M-0x10000000.bin (483032 B, 944 blocks)
[CFE] loadb -> OK
[booti] launched
  ssh ok x1 25.34 23.27

  ssh ok x2 28.57 26.40

  ssh ok x3 31.79 29.51

[SSH] STABLE x3
[VER] [   23.596300] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v1.0.11, BE descriptors, SBPM TX, xrdp_debug=0)
Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[SETUP] READY
Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[PING] --- 192.168.1.2 ping statistics --- | 3 packets transmitted, 3 packets received, 0% packet loss | round-trip min/avg/max = 0.956/1.819/2.669 ms | ===NETDEV=== |   eth0:   19214     122    0    0    0     0          0         0    19556     125    0    0    0     0       0          0 | Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
[SCP] single-shot 13MB MTU=1500
[SCP] rc=1 elapsed=19.5s
[SCP-OUT] Warning: Permanently added '192.168.1.1' (ED25519) to the list of known hosts.
client_loop: send disconnect: Connection reset
D:/UserData/666/mainline_6.12/openwrt_initramfs/squashfs.ubi.bin.v111: Broken pipe
lost connection
[REMOTE] ssh: connect to host 192.168.1.1 port 22: Connection timed out
[DMESG] ssh: connect to host 192.168.1.1 port 22: Connection timed out
[SUMMARY] remote_sha_ok=False elapsed=19.5s scp_rc=1