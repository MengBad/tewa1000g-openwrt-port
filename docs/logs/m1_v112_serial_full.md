loadb n 0x04000000 192.168.1.2:Image.v112
Loading 192.168.1.2:Image.v112 ...
No active ports
No active ports
No active ports
No active ports
No active ports
No active ports
No active ports
Port 0: EGPHY:GMII:0x1 - Link Up 100 Mbps Full duplex
Setting as Active
cpu_tx_ring_init: TX ring initialized. PD ring at 0000000082c40780
Finished loading 27817992 bytes
load 27817992 bytes binary at 0x4000000 successfully.
*** command status = 0
CFE> 
CFE> loadb n 0x08000000 192.168.1.2:bcm6856-tewa-1000g.dtb
Loading 192.168.1.2:bcm6856-tewa-1000g.dtb ...
Finished loading 7166 bytes
load 7166 bytes binary at 0x8000000 successfully.
*** command status = 0
CFE> 
CFE> loadb n 0x10000000 192.168.1.2:u-boot-512M-0x10000000.bin
Loading 192.168.1.2:u-boot-512M-0x10000000.bin ...
Finished loading 483032 bytes
load 483032 bytes binary at 0x10000000 successfully.
*** command status = 0
CFE> 
CFE> go 0x10000000
ubi_find_file: got 96856.dtb  size 2905
/memory = 0x20000000 bytes @ 0x0
Appending CFE version to dtb, ret:0
Appending NVRAM to dtb, ret:0


U-Boot 2027.01-rc3-g55e5c6c34c51-dirty (Dec 01 2026 - 15:38:06 +0000) Broadcom BCM6856

Model: Broadcom BCM96856 Reference Board
DRAM:  512 MiB
Core:  12 devices, 8 uclasses, devicetree: embed
NAND:  256 MiB
MMC:   
Loading Environment from nowhere...Loading Environment from nowhere... OK
In:    serial@640
Out:   serial@640
Err:   serial@640
Model: Broadcom BCM96856 Reference Board
Net:   No ethernet found.
=> booti 0x04000000 - 0x08000000
## Flattened Device Tree blob at 08000000
   Booting using the fdt blob at 0x8000000
Working FDT set to 8000000
   Loading Device Tree to 000000001cf51000, end 000000001cf55bfd ... OK
Working FDT set to 1cf51000

Starting kernel ...

[    0.000000] Booting Linux on physical CPU 0x0000000000 [0x420f1000]
[    0.000000] Linux version 6.12.120 (root@openwrt-builder) (aarch64-openwrt-linux-musl-gcc (OpenWrt GCC 14.3.0 r0-2518b6b) 14.3.0, GNU ld (GNU Binutils) 2.44) #0 SMP Sun Dec  6 12:28:04 2026
[    0.000000] Machine model: Tianyi TEWA-1000G (BCM6856)
[    0.000000] earlycon: bcm63xx_uart0 at MMIO 0x00000000ff800640 (options '115200n8')
[    0.000000] printk: legacy bootconsole [bcm63xx_uart0] enabled
[    0.000000] printk: debug: ignoring loglevel setting.
[    0.000000] OF: reserved mem: 0x0000000000000000..0x000000000000ffff (64 KiB) nomap non-reusable reserved@0
[    0.000000] OF: reserved mem: 0x0000000001000000..0x0000000001ffffff (16384 KiB) nomap non-reusable xrdp-cfe-pool@01000000
[    0.000000] OF: reserved mem: 0x000000000d800000..0x000000000fffffff (40960 KiB) nomap non-reusable reserved@d800000
[    0.000000] Zone ranges:
[    0.000000]   DMA      [mem 0x0000000000000000-0x000000001fffffff]
[    0.000000]   DMA32    empty
[    0.000000]   Normal   empty
[    0.000000] Movable zone start for each node
[    0.000000] Early memory node ranges
[    0.000000]   node   0: [mem 0x0000000000000000-0x000000000000ffff]
[    0.000000]   node   0: [mem 0x0000000000010000-0x0000000000ffffff]
[    0.000000]   node   0: [mem 0x0000000001000000-0x0000000001ffffff]
[    0.000000]   node   0: [mem 0x0000000002000000-0x000000000d7fffff]
[    0.000000]   node   0: [mem 0x000000000d800000-0x000000000fffffff]
[    0.000000]   node   0: [mem 0x0000000010000000-0x000000001fffffff]
[    0.000000] Initmem setup node 0 [mem 0x0000000000000000-0x000000001fffffff]
[    0.000000] percpu: Embedded 18 pages/cpu s33176 r8192 d32360 u73728
[    0.000000] pcpu-alloc: s33176 r8192 d32360 u73728 alloc=18*4096
[    0.000000] pcpu-alloc: [0] 0 [0] 1 
[    0.000000] Detected VIPT I-cache on CPU0
[    0.000000] alternatives: applying boot alternatives
[    0.000000] Kernel command line: coherent_pool=4M cpuidle_sysfs_switch pci=pcie_bus_safe ubi.mtd=rootfs ubi.block=0,rootfs root=/dev/ubiblock0_0 rootfstype=squashfs rootwait earlycon console=ttyS0,115200n8 ignore_loglevel loglevel=8
[    0.000000] Unknown kernel command line parameters "cpuidle_sysfs_switch", will be passed to user space.
[    0.000000] Dentry cache hash table entries: 65536 (order: 7, 524288 bytes, linear)
[    0.000000] Inode-cache hash table entries: 32768 (order: 6, 262144 bytes, linear)
[    0.000000] Built 1 zonelists, mobility grouping on.  Total pages: 131072
[    0.000000] mem auto-init: stack:off, heap alloc:off, heap free:off
[    0.000000] software IO TLB: SWIOTLB bounce buffer size adjusted to 0MB
[    0.000000] software IO TLB: area num 2.
[    0.000000] software IO TLB: mapped [mem 0x000000001f580000-0x000000001f600000] (0MB)
[    0.000000] SLUB: HWalign=64, Order=0-3, MinObjects=0, CPUs=2, Nodes=1
[    0.000000] rcu: Hierarchical RCU implementation.
[    0.000000] rcu: 	RCU restricting CPUs from NR_CPUS=4 to nr_cpu_ids=2.
[    0.000000] 	Tracing variant of Tasks RCU enabled.
[    0.000000] rcu: RCU calculated value of scheduler-enlistment delay is 10 jiffies.
[    0.000000] rcu: Adjusting geometry for rcu_fanout_leaf=16, nr_cpu_ids=2
[    0.000000] RCU Tasks Trace: Setting shift to 1 and lim to 1 rcu_task_cb_adjust=1 rcu_task_cpu_ids=2.
[    0.000000] NR_IRQS: 64, nr_irqs: 64, preallocated irqs: 0
[    0.000000] Root IRQ handler: gic_handle_irq
[    0.000000] rcu: srcu_init: Setting srcu_struct sizes based on contention.
[    0.000000] clocksource: jiffies: mask: 0xffffffff max_cycles: 0xffffffff, max_idle_ns: 19112604462750000 ns
[    0.000000] arch_timer: cp15 timer(s) running at 50.00MHz (virt).
[    0.000000] clocksource: arch_sys_counter: mask: 0xffffffffffffff max_cycles: 0xb8812736b, max_idle_ns: 440795202655 ns
[    0.000000] sched_clock: 56 bits at 50MHz, resolution 20ns, wraps every 4398046511100ns
[    0.008019] Calibrating delay loop (skipped), value calculated using timer frequency.. 100.00 BogoMIPS (lpj=500000)
[    0.018319] pid_max: default: 32768 minimum: 301
[    0.025617] Mount-cache hash table entries: 1024 (order: 1, 8192 bytes, linear)
[    0.032811] Mountpoint-cache hash table entries: 1024 (order: 1, 8192 bytes, linear)
[    0.043226] rcu: Hierarchical SRCU implementation.
[    0.047908] rcu: 	Max phase no-delay instances is 1000.
[    0.053441] smp: Bringing up secondary CPUs ...
[    0.058153] Detected VIPT I-cache on CPU1
[    0.058224] CPU1: Booted secondary processor 0x0000000001 [0x420f1000]
[    0.058296] smp: Brought up 1 node, 2 CPUs
[    0.072738] SMP: Total of 2 processors activated.
[    0.077404] CPU: All CPU(s) started at EL1
[    0.081472] CPU features: detected: 32-bit EL0 Support
[    0.086563] CPU features: detected: CRC32 instructions
[    0.091683] alternatives: applying system-wide alternatives
[    0.097300] CPU features: emulated: Privileged Access Never (PAN) using TTBR0_EL1 switching
[    0.105778] Memory: 426864K/524288K available (7680K kernel code, 798K rwdata, 2056K rodata, 16512K init, 277K bss, 95576K reserved, 0K cma-reserved)
[    0.120504] futex hash table entries: 512 (order: 3, 32768 bytes, linear)
[    0.127224] 25888 pages in range for non-PLT usage
[    0.127228] 517408 pages in range for PLT usage
[    0.133110] pinctrl core: initialized pinctrl subsystem
[    0.143609] NET: Registered PF_NETLINK/PF_ROUTE protocol family
[    0.150015] DMA: preallocated 4096 KiB GFP_KERNEL pool for atomic allocations
[    0.157362] DMA: preallocated 4096 KiB GFP_KERNEL|GFP_DMA pool for atomic allocations
[    0.165384] DMA: preallocated 4096 KiB GFP_KERNEL|GFP_DMA32 pool for atomic allocations
[    0.173538] ASID allocator initialised with 65536 entries
[    0.179168] /axi@81000000/interrupt-controller@1000: Fixed dependency cycle(s) with /axi@81000000/interrupt-controller@1000
[    0.201782] cryptd: max_cpu_qlen set to 1000
[    0.208393] clocksource: Switched to clocksource arch_sys_counter
[    0.216004] NET: Registered PF_INET protocol family
[    0.220876] IP idents hash table entries: 8192 (order: 4, 65536 bytes, linear)
[    0.229102] tcp_listen_portaddr_hash hash table entries: 256 (order: 0, 4096 bytes, linear)
[    0.237327] Table-perturb hash table entries: 65536 (order: 6, 262144 bytes, linear)
[    0.245022] TCP established hash table entries: 4096 (order: 3, 32768 bytes, linear)
[    0.252732] TCP bind hash table entries: 4096 (order: 5, 131072 bytes, linear)
[    0.259967] TCP: Hash tables configured (established 4096 bind 4096)
[    0.266400] MPTCP token hash table entries: 512 (order: 2, 12288 bytes, linear)
[    0.273680] UDP hash table entries: 256 (order: 1, 8192 bytes, linear)
[    0.280105] UDP-Lite hash table entries: 256 (order: 1, 8192 bytes, linear)
[    0.287259] NET: Registered PF_UNIX/PF_LOCAL protocol family
[    0.292840] PCI: CLS 0 bytes, default 64
[    0.298755] workingset: timestamp_bits=46 max_order=17 bucket_order=0
[    0.305462] squashfs: version 4.0 (2009/01/31) Phillip Lougher
[    0.311226] jffs2: version 2.2 (NAND) (SUMMARY) (LZMA) (RTIME) (CMODE_PRIORITY) (c) 2001-2006 Red Hat, Inc.
[    0.339424] bcm-pmb ffb20100.power-controller: bcm6856 pmb cfg=0x10003f14 num_regs=256
[    0.347785] ff800640.serial: ttyS0 at MMIO 0xff800640 (irq = 14, base_baud = 6250000) is a bcm63xx_uart�+�r�������printk: legacy console [ttyS0] enabled
[    0.357105] printk: legacy console [ttyS0] enabled
[    0.366542] printk: legacy bootconsole [bcm63xx_uart0] disabled
[    0.366542] printk: legacy bootconsole [bcm63xx_uart0] disabled
[    0.379895] nand: device found, Manufacturer ID: 0x2c, Chip ID: 0xda
[    0.386137] nand: Micron MT29F2G08ABAGAWP
[    0.390137] nand: 256 MiB, SLC, erase size: 128 KiB, page size: 2048, OOB size: 128
[    0.397725] bcmbca_nand ff801800.nand-controller: detected 256MiB total, 128KiB blocks, 2KiB pages, 27B OOB, 8-bit, BCH-8
[    0.409719] Bad block table found at page 131008, version 0x01
[    0.416361] Bad block table found at page 130944, version 0x01
[    0.422342] 5 fixed-partitions partitions found on MTD device brcmnand.0
[    0.428933] Creating 5 MTD partitions on "brcmnand.0":
[    0.434022] 0x000000000000-0x000000100000 : "nvram"
[    0.439332] 0x000000100000-0x000003e00000 : "rootfs_update"
[    0.445053] 0x000003e00000-0x000007b00000 : "rootfs"
[    0.450242] mtd: setting mtd2 (rootfs) as root device
[    0.455185] 0x000007b00000-0x00000fb00000 : "saf"
[    0.460371] 0x00000fb00000-0x00000ff00000 : "data"
[    0.467944] ------------[ cut here ]------------
[    0.472523] memremap attempted on ram 0x0000000000010000 size: 0x8000
[    0.478884] WARNING: CPU: 0 PID: 1 at memremap+0x208/0x210
[    0.484296] Modules linked in:
[    0.487322] CPU: 0 UID: 0 PID: 1 Comm: swapper/0 Not tainted 6.12.120 #0
[    0.493971] Hardware name: Tianyi TEWA-1000G (BCM6856) (DT)
[    0.499502] pstate: 60400005 (nZCv daif +PAN -UAO -TCO -DIT -SSBS BTYPE=--)
[    0.506413] pc : memremap+0x208/0x210
[    0.510042] lr : memremap+0x208/0x210
[    0.513670] sp : ffffffc081afbb20
[    0.516953] x29: ffffffc081afbb20 x28: 0000000000000000 x27: 0000000000000000
[    0.524039] x26: 0000000000000000 x25: ffffffc0809f5768 x24: ffffff8003fa0128
[    0.531124] x23: 0000000000000004 x22: ffffff800066d010 x21: 0000000000008000
[    0.538208] x20: 0000000000000000 x19: 0000000000000004 x18: ffffffc0819dca48
[    0.545294] x17: 00000000313a431e x16: 0000000042990f78 x15: 0000000000000072
[    0.552377] x14: ffffffc081afb910 x13: 00000000ffffffea x12: ffffffc081a349f0
[    0.559463] x11: ffffffc0819dca48 x10: ffffffc081a34a48 x9 : 0000000000000001
[    0.566547] x8 : 0000000000000001 x7 : 0000000000017fe8 x6 : c0000000ffffefff
[    0.573632] x5 : 0000000000057fa8 x4 : 0000000000000000 x3 : ffffffc081afb910
[    0.580718] x2 : ffffffc0819dc978 x1 : ffffffc0819dc978 x0 : 0000000000000039
[    0.587803] Call trace:
[    0.590222]  memremap+0x208/0x210
[    0.593504]  devm_memremap+0x60/0xc4
[    0.597046]  bcm6856_xrdp_probe+0x2a4/0x4c8
[    0.601194]  platform_probe+0x68/0xd8
[    0.604823]  really_probe+0xbc/0x2bc
[    0.608365]  __driver_probe_device+0x80/0x14c
[    0.612685]  driver_probe_device+0x40/0xf0
[    0.616746]  __driver_attach+0x94/0x180
[    0.620548]  bus_for_each_dev+0x64/0xb8
[    0.624350]  driver_attach+0x24/0x3c
[    0.627891]  bus_add_driver+0xe4/0x20c
[    0.631607]  driver_register+0x68/0x124
[    0.635409]  __platform_driver_register+0x24/0x30
[    0.640074]  bcm6856_xrdp_driver_init+0x1c/0x28
[    0.644566]  do_one_initcall+0x50/0x210
[    0.648368]  kernel_init_freeable+0x240/0x29c
[    0.652689]  kernel_init+0x20/0x120
[    0.656145]  ret_from_fork+0x10/0x20
[    0.659687] ---[ end trace 0000000000000000 ]---
[    0.664290] bcm6856-xrdp-eth 82c00000.ethernet: XRDP: CFE low TX window 00010000 not mapped (-6); publish stays in the coherent buffer
[    0.676289] bcm6856-xrdp-eth 82c00000.ethernet: XRDP CPU-TX frame buffer: phys=0x00000000007c4000 slot=0 cfe_window=unavailable
[    0.687693] bcm6856-xrdp-eth 82c00000.ethernet (unnamed net_device) (uninitialized): netif_napi_add_weight() called with weight 256
[    0.699774] bcm6856-xrdp-eth 82c00000.ethernet: BCM6856 XRDP eth0 registered (v1.0.12, BE RX descriptors, CPU-TX 8-slot ring + 82c00800 handshake, autoprobe tx_fmt=0)
[    0.714543] i2c_dev: i2c /dev entries driver
[    0.718941] brcmstb-i2c ff802100.i2c: leaving current clock-frequency @ 375000Hz
[    0.726319] brcmstb-i2c ff802100.i2c: i2c0@100000hz registered in interrupt mode
[    0.734324] NET: Registered PF_INET6 protocol family
[    0.740067] Segment Routing with IPv6
[    0.743662] In-situ OAM (IOAM) with IPv6
[    0.747570] NET: Registered PF_PACKET protocol family
[    0.752626] 8021q: 802.1Q VLAN Support v1.8
[    0.766543] bcm-pmb ffb20100.power-controller: power_on_device bus=0 dev=4 caps=0x404 zones=4
[    0.775111] bcm-pmb ffb20100.power-controller: zone 0 dev=4 before=0xca4e1920 after=0x2c001920
[    0.783735] bcm-pmb ffb20100.power-controller: zone 1 dev=4 before=0xca4e1920 after=0x2c001920
[    0.792354] bcm-pmb ffb20100.power-controller: zone 2 dev=4 before=0xca4e1920 after=0x2c001920
[    0.800967] bcm-pmb ffb20100.power-controller: zone 3 dev=4 before=0xca4e1920 after=0x2c001920
[    0.809481] brcmstb-usb-phy 8000c200.usb-phy: Clock not found in Device Tree
[    0.816569] brcmstb-usb-phy 8000c200.usb-phy: USB3.0 clock not found in Device Tree
[    0.824112] brcmstb-usb-phy 8000c200.usb-phy: Suspend Clock not found in Device Tree
[    0.831796] brcmstb-usb-phy 8000c200.usb-phy: Wake interrupt missing, system wake not supported
[    0.840724] bcm-pmb ffb20100.power-controller: zone 0 dev=7 before=0xca4e1924 after=0x2c001924
[    0.849221] brcm-pcie 80040000.pcie: host bridge /pcie@80040000 ranges:
[    0.855783] brcm-pcie 80040000.pcie:      MEM 0x0090000000..0x009fffffff -> 0x0090000000
[    0.863819] brcm-pcie 80040000.pcie:   IB MEM 0x0000000000..0x001fffffff -> 0x0000000000
[    0.871873] brcm-pcie 80040000.pcie: bcm6856 pre-setup: rev=0x0321
[    0.877977] brcm-pcie 80040000.pcie: bcm6856 pre-setup: ctrl=0x00000000 status=0x0001e08f misc=0x00160000 linkcap=0x00315e12
[    0.889549] brcm-pcie 80040000.pcie: bcm6856: INTx unmask: 0x940c=0x00000000 0x9114=0x00000000
[    0.898032] brcm-pcie 80040000.pcie: bcm6856 post-setup: rev=0x0321 ctrl=0x00000000 status=0x0001e08f misc=0x70263480 linkcap=0x00315e12 rgr1(0x9210)=0x00000000
[    0.912481] brcm-pcie 80040000.pcie: PCI host bridge to bus 0000:00
[    0.918646] pci_bus 0000:00: root bus resource [bus 00-ff]
[    0.924072] pci_bus 0000:00: root bus resource [mem 0x90000000-0x9fffffff]
[    0.930934] pci 0000:00:00.0: [14e4:6856] type 01 class 0x060400 PCIe Root Port
[    0.938163] pci 0000:00:00.0: PCI bridge to [bus 00]
[    0.943091] pci 0000:00:00.0:   bridge window [mem 0x00000000-0x000fffff]
[    0.949832] pci 0000:00:00.0:   bridge window [mem 0x00000000-0x000fffff 64bit pref]
[    0.957539] pci 0000:00:00.0: PME# supported from D0 D3hot
[    0.963249] pci 0000:00:00.0: bridge configuration invalid ([bus 00-00]), reconfiguring
[    1.078397] brcm-pcie 80040000.pcie: clkreq-mode set to default
[    1.084206] brcm-pcie 80040000.pcie: link up, 5.0 GT/s PCIe x1 (!SSC)
[    1.090638] pci 0000:01:00.0: [14e4:4360] type 00 class 0x028000 PCIe Endpoint
[    1.097786] pci 0000:01:00.0: BAR 0 [mem 0x00000000-0x00007fff 64bit]
[    1.104288] pci 0000:01:00.0: supports D1 D2
[    1.108620] pci_bus 0000:01: busn_res: [bus 01-ff] end is updated to 01
[    1.115128] pci 0000:00:00.0: bridge window [mem 0x90000000-0x900fffff]: assigned
[    1.122550] pci 0000:01:00.0: BAR 0 [mem 0x90000000-0x90007fff 64bit]: assigned
[    1.129812] pci 0000:00:00.0: PCI bridge to [bus 01]
[    1.134725] pci 0000:00:00.0:   bridge window [mem 0x90000000-0x900fffff]
[    1.141471] pci_bus 0000:00: resource 4 [mem 0x90000000-0x9fffffff]
[    1.147683] pci_bus 0000:01: resource 1 [mem 0x90000000-0x900fffff]
[    1.153912] pci 0000:00:00.0: Max Payload Size set to  512/ 512 (was  128), Max Read Rq  512
[    1.162295] pci 0000:01:00.0: Max Payload Size set to  512/ 512 (was  128), Max Read Rq  512
[    1.170816] pcieport 0000:00:00.0: enabling device (0000 -> 0002)
[    1.176883] pcieport 0000:00:00.0: PME: Signaling with IRQ 16
[    1.182955] bcm-pmb ffb20100.power-controller: zone 0 dev=8 before=0xca4e1924 after=0x2c001924
[    1.191454] brcm-pcie 80050000.pcie: host bridge /pcie@80050000 ranges:
[    1.198012] brcm-pcie 80050000.pcie:      MEM 0x00a0000000..0x00afffffff -> 0x00a0000000
[    1.206053] brcm-pcie 80050000.pcie:   IB MEM 0x0000000000..0x001fffffff -> 0x0000000000
[    1.214111] brcm-pcie 80050000.pcie: bcm6856 pre-setup: rev=0x0321
[    1.220216] brcm-pcie 80050000.pcie: bcm6856 pre-setup: ctrl=0x00000000 status=0x0001e08f misc=0x00160000 linkcap=0x00315e12
[    1.231777] brcm-pcie 80050000.pcie: bcm6856: INTx unmask: 0x940c=0x00000000 0x9114=0x00000000
[    1.240278] brcm-pcie 80050000.pcie: bcm6856 post-setup: rev=0x0321 ctrl=0x00000000 status=0x0001e08f misc=0x70263480 linkcap=0x00315e12 rgr1(0x9210)=0x00000000
[    1.254610] brcm-pcie 80050000.pcie: PCI host bridge to bus 0001:00
[    1.260765] pci_bus 0001:00: root bus resource [bus 00-ff]
[    1.266199] pci_bus 0001:00: root bus resource [mem 0xa0000000-0xafffffff]
[    1.273047] pci 0001:00:00.0: [14e4:6856] type 01 class 0x060400 PCIe Root Port
[    1.280294] pci 0001:00:00.0: PCI bridge to [bus 00]
[    1.285208] pci 0001:00:00.0:   bridge window [mem 0x00000000-0x000fffff]
[    1.291951] pci 0001:00:00.0:   bridge window [mem 0x00000000-0x000fffff 64bit pref]
[    1.299667] pci 0001:00:00.0: PME# supported from D0 D3hot
[    1.305374] pci 0001:00:00.0: bridge configuration invalid ([bus 00-00]), reconfiguring
[    1.428391] brcm-pcie 80050000.pcie: clkreq-mode set to default
[    1.434195] brcm-pcie 80050000.pcie: link up, 2.5 GT/s PCIe x1 (!SSC)
[    1.440622] pci 0001:01:00.0: [14e4:a8db] type 00 class 0x028000 PCIe Endpoint
[    1.447776] pci 0001:01:00.0: BAR 0 [mem 0x00000000-0x00007fff 64bit]
[    1.454194] pci 0001:01:00.0: enabling Extended Tags
[    1.459169] pci 0001:01:00.0: supports D1 D2
[    1.463481] pci_bus 0001:01: busn_res: [bus 01-ff] end is updated to 01
[    1.469993] pci 0001:00:00.0: bridge window [mem 0xa0000000-0xa00fffff]: assigned
[    1.477406] pci 0001:01:00.0: BAR 0 [mem 0xa0000000-0xa0007fff 64bit]: assigned
[    1.484674] pci 0001:00:00.0: PCI bridge to [bus 01]
[    1.489593] pci 0001:00:00.0:   bridge window [mem 0xa0000000-0xa00fffff]
[    1.496326] pci_bus 0001:00: resource 4 [mem 0xa0000000-0xafffffff]
[    1.502550] pci_bus 0001:01: resource 1 [mem 0xa0000000-0xa00fffff]
[    1.508773] pci 0001:00:00.0: Max Payload Size set to  128/ 512 (was  128), Max Read Rq  512
[    1.517153] pci 0001:01:00.0: Max Payload Size set to  128/ 128 (was  128), Max Read Rq  512
[    1.525667] pcieport 0001:00:00.0: enabling device (0000 -> 0002)
[    1.531726] pcieport 0001:00:00.0: PME: Signaling with IRQ 17
[    1.537975] ubi0: attaching mtd2
[    1.737040] ubi0: scanning is finished
[    1.745450] ubi0 warning: ubi_eba_init: cannot reserve enough PEBs for bad PEB handling, reserved 1, need 40
[    1.788957] ubi0: attached mtd2 (name "rootfs", size 61 MiB)
[    1.794509] ubi0: PEB size: 131072 bytes (128 KiB), LEB size: 126976 bytes
[    1.801340] ubi0: min./max. I/O unit sizes: 2048/2048, sub-page size 2048
[    1.808072] ubi0: VID header offset: 2048 (aligned 2048), data offset: 4096
[    1.814987] ubi0: good PEBs: 488, bad PEBs: 0, corrupted PEBs: 0
[    1.820949] ubi0: user volume: 4, internal volumes: 1, max. volumes count: 128
[    1.828117] ubi0: max/mean erase counter: 1/0, WL threshold: 4096, image sequence number: 81591078
[    1.837020] ubi0: available PEBs: 0, total reserved PEBs: 488, PEBs reserved for bad PEB handling: 1
[    1.846098] ubi0: background thread "ubi_bgt0d" started, PID 302
[    1.846179] clk: Disabling unused clocks
[    1.855943] PM: genpd: Disabling unused power domains
[    1.867064] Freeing unused kernel memory: 16512K
[    1.871663] Run /init as init process
[    1.875218]   with arguments:
[    1.878156]     /init
[    1.880408]     cpuidle_sysfs_switch
[    1.883945]   with environment:
[    1.887056]     HOME=/
[    1.889392]     TERM=linux
[    2.048525] init: Console is alive
[    2.056937] kmodloader: loading kernel modules from /etc/modules-boot.d/*
[    2.072814] usbcore: registered new interface driver usbfs
[    2.078221] usbcore: registered new interface driver hub
[    2.083549] usbcore: registered new device driver usb
[    2.089238] gpio_button_hotplug: loading out-of-tree module taints kernel.
[    2.103664] ehci-platform 8000c300.usb: EHCI Host Controller
[    2.109266] ehci-platform 8000c300.usb: new USB bus registered, assigned bus number 1
[    2.117066] ehci-platform 8000c300.usb: irq 18, io mem 0x8000c300
[    2.118398] ehci-platform 8000c500.usb: EHCI Host Controller
[    2.128686] ehci-platform 8000c500.usb: new USB bus registered, assigned bus number 2
[    2.136478] ehci-platform 8000c500.usb: irq 19, io mem 0x8000c500
[    2.138407] ehci-platform 8000c300.usb: USB 2.0 started, EHCI 1.00
[    2.149182] hub 1-0:1.0: USB hub found
[    2.152874] hub 1-0:1.0: 1 port detected
[    2.168404] ehci-platform 8000c500.usb: USB 2.0 started, EHCI 1.00
[    2.174872] hub 2-0:1.0: USB hub found
[    2.178605] hub 2-0:1.0: 1 port detected
[    2.185452] ohci-platform 8000c600.usb: Generic Platform OHCI controller
[    2.185490] ohci-platform 8000c400.usb: Generic Platform OHCI controller
[    2.192104] ohci-platform 8000c600.usb: new USB bus registered, assigned bus number 3
[    2.198716] ohci-platform 8000c400.usb: new USB bus registered, assigned bus number 4
[    2.198819] ohci-platform 8000c400.usb: irq 21, io mem 0x8000c400
[    2.206517] ohci-platform 8000c600.usb: irq 20, io mem 0x8000c600
[    2.272840] hub 4-0:1.0: USB hub found
[    2.276552] hub 4-0:1.0: 1 port detected
[    2.292795] hub 3-0:1.0: USB hub found
[    2.296496] hub 3-0:1.0: 1 port detected
[    2.308132] xhci-hcd 8000d000.usb: xHCI Host Controller
[    2.313286] xhci-hcd 8000d000.usb: new USB bus registered, assigned bus number 5
[    2.320704] xhci-hcd 8000d000.usb: USB2 root hub has no ports
[    2.326332] xhci-hcd 8000d000.usb: Host supports USB 3.0 SuperSpeed
[    2.332570] xhci-hcd 8000d000.usb: hcc params 0x0250f17d hci version 0x100 quirks 0x0000000000000010
[    2.341664] xhci-hcd 8000d000.usb: irq 22, io mem 0x8000d000
[    2.347399] usb usb5: We don't know the algorithms for LPM for this host, disabling LPM.
[    2.355789] hub 5-0:1.0: USB hub found
[    2.359545] hub 5-0:1.0: 1 port detected
[    2.364236] kmodloader: done loading kernel modules from /etc/modules-boot.d/*
[    2.379008] init: - preinit -
[   10.288399] random: crng init done
Cannot parse config file '/etc/fw_env.config': No such file or directory
Failed to find NVMEM device
[   10.350994] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 PROBE feed-obj@0116c9b8: id=16 valid=1 entries=512 esz=8 maxf=2048 type=2 mem=01175b80 base=01175a18 ri=51 wi=50
[   10.366801] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 PROBE cpuring-obj@0116c0b8: entries=1024 esz=16 type=0 mem=0127e4c0 base=0127e368 ri=51 wi=51
[   10.380934] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 PROBE feed-hdr@01175a18: w00=0000 w02=0000 w06=0000 w08=00000000 w0c=0800 w0f=00
[   10.393984] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 RNRHDR 82c00000: 01bb ba00 0000 ba00 0000 ba00 0000 ba00
[   10.404952] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 RNRHDR 82c00800: 01bb ba00 0000 ba00 0000 ba00 0000 ba00
[   10.415929] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 RNRHDR 82c00900: ddda ba00 ddda ba00 ddda ba00 ddda ba00
[   10.426905] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.12 RNRHDR 82c00c00: ddda ba00 ddda ba00 ddda ba00 ddda ba00
[   10.437874] Unable to handle kernel paging request at virtual address ffffffc081b36000
[   10.445731] Mem abort info:
[   10.448502]   ESR = 0x0000000096000007
[   10.452208]   EC = 0x25: DABT (current EL), IL = 32 bits
[   10.457478]   SET = 0, FnV = 0
[   10.460508]   EA = 0, S1PTW = 0
[   10.463612]   FSC = 0x07: level 3 translation fault
[   10.468456] Data abort info:
[   10.471301]   ISV = 0, ISS = 0x00000007, ISS2 = 0x00000000
[   10.476745]   CM = 0, WnR = 0, TnD = 0, TagAccess = 0
[   10.481760]   GCS = 0, Overlay = 0, DirtyBit = 0, Xs = 0
[   10.487027] swapper pgtable: 4k pages, 39-bit VAs, pgdp=0000000004999000
[   10.493683] [ffffffc081b36000] pgd=1000000005ace003, p4d=1000000005ace003, pud=1000000005ace003, pmd=1000000005ad3003, pte=0000000000000000
[   10.506127] Internal error: Oops: 0000000096000007 [#1] SMP
[   10.511651] Modules linked in: xhci_plat_hcd xhci_pci xhci_hcd ohci_platform ohci_hcd fsl_mph_dr_of ehci_platform ehci_fsl ehci_hcd gpio_button_hotplug(O) usbcore nls_base usb_common ssb mii crc32c_generic
[   10.529797] CPU: 0 UID: 0 PID: 439 Comm: ip Tainted: G        W  O       6.12.120 #0
[   10.537487] Tainted: [W]=WARN, [O]=OOT_MODULE
[   10.541804] Hardware name: Tianyi TEWA-1000G (BCM6856) (DT)
[   10.547334] pstate: 20400005 (nzCv daif +PAN -UAO -TCO -DIT -SSBS BTYPE=--)
[   10.554246] pc : bcm6856_xrdp_open+0xa4/0x7d8
[   10.558565] lr : bcm6856_xrdp_open+0xfc/0x7d8
[   10.562885] sp : ffffffc082903aa0
[   10.566168] x29: ffffffc082903ad0 x28: ffffff8005f72000 x27: ffffff8005f24e00
[   10.573254] x26: 0000000000401003 x25: 0000000000000008 x24: 0000000000000200
[   10.580338] x23: 0000000082c00000 x22: ffffffc0807e0f20 x21: ffffffc0807e0f24
[   10.587423] x20: ffffff8005f72940 x19: ffffffc082903b40 x18: ffffffc0819dca48
[   10.594508] x17: 6332382052444852 x16: 4e522032312e302e x15: 0000000000000135
[   10.601592] x14: ffffffc0829037a0 x13: 00000000ffffffea x12: ffffffc081a349f0
[   10.608677] x11: ffffffc0819dca48 x10: ffffffc081a34a48 x9 : 0000000000000001
[   10.615762] x8 : 0000000000000001 x7 : 0000000000017fe8 x6 : c0000000ffffefff
[   10.622847] x5 : 0000000000057fa8 x4 : ffffffc081b35ffe x3 : ffffffc082903b42
[   10.629931] x2 : 0000000000001000 x1 : 0000000000000ffe x0 : 0000000000000001
[   10.637016] Call trace:
[   10.639437]  bcm6856_xrdp_open+0xa4/0x7d8
[   10.643410]  __dev_open+0xf4/0x174
[   10.646780]  __dev_change_flags+0x15c/0x1bc
[   10.650927]  dev_change_flags+0x24/0x74
[   10.654729]  devinet_ioctl+0x330/0x5e4
[   10.658444]  inet_ioctl+0x230/0x280
[   10.661900]  sock_ioctl+0x2f4/0x448
[   10.665355]  __arm64_sys_ioctl+0x2a0/0xe80
[   10.669417]  invoke_syscall.constprop.0+0x58/0xe0
[   10.674082]  do_el0_svc+0x40/0xc0
[   10.677366]  el0_svc+0x24/0xdc
[   10.680389]  el0t_64_sync_handler+0xc8/0xdc
[   10.684536]  el0t_64_sync+0x178/0x17c
[   10.688170] Code: 2a0203e1 d1000821 8b010084 8b000663 (78607881) 
[   10.694215] ---[ end trace 0000000000000000 ]---
[   10.698794] Kernel panic - not syncing: Oops: Fatal exception
[   10.704496] SMP: stopping secondary CPUs
[   10.708388] Kernel Offset: disabled
[   10.711839] CPU features: 0x00,00000000,00000000,0200400b
[   10.717196] Memory Limit: none
[   10.720222] Rebooting in 1 seconds..
----
BTRM
V1.0
R1.0
L1CD
MMUI
MMU9
DATA
ZBBS
MAIN
OTP?
OTPP
USBT
NAND
IMG?
IMGL
UHD?
UHDP
RLO?
RLOP
UBI?
UBIP
PASS
----
HELO
5.0205DW1-1.0.38-163.156
CPU0
L1CD
MMUI
MMUC
ZBBS
MAIN
Boot Strap Register:  0x12008076
NVRAM memcfg 0x142f
MCB chksum 0x7a5e439d, config 0x142f

MemsysInit hpg0_generic_aarch64 3.5.1.1 20171009
DDR3
8262B278 80180000 801A0000 00000000 00000000 0010598A
MCB rev=0x00000501 Ref ID=0x0598A Sub Bld=0x001
Dram Timing 12-12-12

start of memsys_begin
mc_cfg_init(): Initialize the default values on mc_cfg
init_memc_dram_profile(): Initializing MEMC DRAM profile
---------------------------------------------------------------
MEMC DRAM profile (memc_dram_profile_struct) values:
====================================================
PART values:
  part_speed_grade    = 14 
  part_size_Mbits     = 4096 (DRAM size in MegaBits)
  part_row_bits       = 15 (number of row bits)
  part_col_bits       = 10 (number of column bits)
  part_ba_bits        = 3 (number of bank bits)
  part_width_bits     = 16 (DRAM width in bits)
NUMER OF PARTS:
  part_num            = 1 (Number of parts)
TOTAL values:
  total_size_Mbits    = 4096 (DRAM size in MegaBits)
  total_cs_bits       = 0 (number of cs bits, for dual_rank mode)
  total_width_bits    = 16 (DRAM width in bits)
  total_burst_bytes   = 16 (Number of bytes per DRAM access)
  total_max_byte_addr = 0x1fffffff (Maximum/last DRAM byte address)
                        (Number of bits in total_max_byte_addr is 29)
                        (i.e. total_max_byte_addr goes from bit 0 to bit 28)
  ddr_2T_mode         = 0
  ddr_hdp_mode        = 1
  large_page          = 1
  ddr_dual_rank       = 0
  cs_mode             = 0
MEMC timing (memc_dram_timing_cfg_struct) values:
====================================================
  MC_CHN_TIM_TIM1_0 register fields:
    tCwl   = 9
    tRP    = 12
    tCL    = 12
    tRCD   = 12
  MC_CHN_TIM_TIM1_1 register fields:
    tCCD_L = 4
    tCCD   = 4
    tRRD_L = 6
    tRRD   = 6
  MC_CHN_TIM_TIM1_2 register fields:
    tFAW   = 33
    tRTP   = 7
    tRCr   = 44
  MC_CHN_TIM_TIM1_3 register fields:
    tWTR_L = 7
    tWTR   = 7
    tWR_L  = 14
    tWR    = 14
  MC_CHN_TIM_TIM2 register fields:
    tR2R   = 0
    tR2W   = 2
    tW2R   = 2
    tW2W   = 0
    tAL    = 0
    tRFC   = 244
Poll PHY Status register
PHY Status= 1
Disable Auto-Refresh
refresh_ctrl_cfg writing to refresh control register (dram_clk_freq_MHz=933 ; ref_rate=0xd4 ; ref_disable=1)
[0x8018020c] = 0x8000d400
[0x80180200] = 0x00000305
End of memsys_begin
Add/Ctl Alignment
Coarse Adj=0x087 deg, cmd steps=0x0BA
reg 0x801A0090 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A0094 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A0098 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A009C set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00A0 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00A4 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00A8 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00AC set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00B0 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00B4 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00B8 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00BC set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00C0 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00C4 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00C8 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00CC set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00D0 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00D4 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00D8 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00DC set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00E0 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00E4 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00E8 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00EC set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00F0 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00F4 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00F8 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A00FC set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A0100 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A0108 set to VDL 0x047 with Fine Adj=0x01 deg
reg 0x801A010C set to VDL 0x047 with Fine Adj=0x01 deg
HP RX TRIM
itrim = 0x0
lstrim = 0x9

ZQ Cal HP PHY
 R in Ohm
 P: Finger=0x364 Term=0x7C Drv=0x27
 N: Finger=0x336 Term=0x75 Drv=0x27

PLL Ref(Hz)=0x02FAF080 UI STEPS=0x05D
 DDR CLK(MHz)=0x39F WL CLK dly(ps)=0x0C8 bitT(ps)=0x21B VDLsize(fs)=0x16A3 CLK_VDL=0x023
start of memc_init
[0x80180004] = 0x0110061f
[0x80180234] = 0x00001101
Enable Auto-Refresh
refresh_ctrl_cfg writing to refresh control register (dram_clk_freq_MHz=933 ; ref_rate=0xd4 ; ref_disable=0)
[0x8018020c] = 0x0000d400
[0x80180110] = 0x11100f0e
[0x80180114] = 0x15141312
[0x80180118] = 0x19181716
[0x8018011c] = 0x001c1b1a
[0x80180124] = 0x04000000
[0x80180128] = 0x08070605
[0x8018012c] = 0x00000a09
[0x80180134] = 0x000d0c0b
 Writing to MC_CHN_CFG_CNFG reg; data=0x00000000
[0x80180100] = 0x00000000
cfg_memc_timing_ctrl() Called
[0x80180214] = 0x090c0c0c
[0x80180218] = 0x04040606
[0x8018021c] = 0x2100072c
[0x80180220] = 0x07070e0e
[0x80180224] = 0x120000f4
End of memc_init
start of pre_shmoo
[0x80180004] = 0xc110071f
end of pre_shmoo

SHMOO 28nm
801A0000 80180800 00000000 00020000 00000000

Shmoo WL

One UI Steps : 0x68

disable_dram_refresh
refresh_ctrl_cfg writing to refresh control register (dram_clk_freq_MHz=933 ; ref_rate=0xd4 ; ref_disable=1)
[0x8018020c] = 0x8000d400
auto-clk result = 00B (filter=0C steps)
initial CLK shift = 023
final CLK shift   = 00B

disable_dram_refresh
refresh_ctrl_cfg writing to refresh control register (dram_clk_freq_MHz=933 ; ref_rate=0xd4 ; ref_disable=1)
[0x8018020c] = 0x8000d400
enable_dram_refresh
refresh_ctrl_cfg writing to refresh control register (dram_clk_freq_MHz=933 ; ref_rate=0xd4 ; ref_disable=0)
[0x8018020c] = 0x0000d400
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 S--------------X----------------------------------------------------------------------------------------
01 S------------------------------X------------------------------------------------------------------------

Shmoo RD En
FORCED WR ODT = 0x00001800
 DQSN DRIVE PAD CONTROL (from) (to)
 B0 00039ED5 00079ED5
 B1 00039ED5 00079ED5
B0 RISE UI=1 VDL=3B PICK UI=2 VDL=3B
B1 RISE UI=1 VDL=1D PICK UI=2 VDL=1D
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 --S--------------------------------------------------------X+++++++++++++++-----------------------------
01 --S--------------------------X+++++++++++++++-----------------------------------------------------------

Shmoo RD DQ NP
DQS :
B0 VDL=5D ok
B1 VDL=5D ok
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 ------------------------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++
01 --------------------------++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++
02 --------------------------++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++
03 ----------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++
04 ------------------------+++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++-
05 ----------------+-+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++------
06 ---------------------++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++--
07 --------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++--
08 ------------------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++------
09 ---------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++-------
10 ------------------++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++-----
11 --------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++-------
12 ------------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++---
13 -----------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++----------
14 ---------------++++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++----
15 ------------++++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++-------

Shmoo RD DQ P
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 ----------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++
01 ------------------------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++
02 ----------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++
03 --------------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++
04 --------------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++-
05 ------------++++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++++------
06 ------------------++++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++-
07 ----------------++++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++++--
08 --------------------++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++------
09 ---------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++------
10 ------------------++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++-----
11 --------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++------
12 ------------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++--
13 -----------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++----------
14 --------------+++++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++++--
15 ------------++++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++++------

Shmoo RD DQ N
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 -----------------------++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++
01 --------------------------++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++
02 --------------------------++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++
03 ----------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++
04 -----------------------++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++
05 ----------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++----
06 --------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++--
07 -------------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++--
08 ----------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++----
09 -------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++--------
10 ----------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++----
11 --------------+++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++-------
12 ------------------++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++----
13 -----------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++---------
14 ---------------+++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++++-----
15 ------------++++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++++------

RD DQS adjustments :
BL0: Start: 0x5D Final: 0x5D
BL1: Start: 0x5D Final: 0x5D

Shmoo WR DQ
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 -----------------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++-------
01 ----------------++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++-----------
02 --------------------+++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++--------
03 ----------------++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++-----------
04 ----------------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++--------
05 -----------++++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++------------
06 ------------------+++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++-------
07 ---------------++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++------------
08 ------------+++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++-----------------
09 ----------++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++-----------------
10 -------------+++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++----------------
11 -------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++-----------------
12 -----------++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++---------------
13 --+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++----------------------
14 --------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++----------------
15 -------+++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++------------------

Shmoo WR DM
WR DM
   00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001111
   00000000001111111111222222222233333333334444444444555555555566666666667777777777888888888899999999990000
   01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123
00 --------------+++++++++++++++++++++++++++++++++++++++X++++++++++++++++++++++++++++++++++++++++----------
01 -++++++++++++++++++++++++++++++++++++++++X+++++++++++++++++++++++++++++++++++++++++---------------------
start of memsys_end
[0x80180004] = 0x8110071f
[0x80180010] = 0x00000009
end of memsys_end
DDR test done successfully
FPS0
----
PAR1
U000
COM1
UBI#
0000
BT00
0008
----
PAR2
U000
COM1
UBI#
0000
BT00
0496
----
TRY2
NAN3
UBI!
NAN5


Base: 5.2_05DW1
CFE version 1.0.38-163.156 for BCM96856 (64bit,SP,LE)
Build Date: Wed Jan 20 16:42:41 CST 2021 (publisher@publisher.rd.scty)
Copyright (C) 2000-2015 Broadcom Corporation.

Boot Strap Register:  0x12008076
Chip ID: BCM68560_B1, Broadcom B53 Dual Core: 1500MHz
RDP: 1400MHz
Total Memory: 536870912 bytes (512MB)
Status wait timeout: nandsts=0x10000000 mask=0x40000000, count=0
NAND ECC BCH-8, page size 0x800 bytes, spare size used 108 bytes
NAND flash device: Micron MT29F2G08ABA, id 0x2cda block 128KB size 262144KB
CPU1
Take PMC out of reset
waiting for PMC finish booting
PMC rev: 3.1.9.427360 running
Dump Current setting of SWREGs
1.0D, reg=0x00, val=0xc690
1.0D, reg=0x01, val=0x0d06
1.0D, reg=0x02, val=0xcb12
1.0D, reg=0x03, val=0x5372
1.0D, reg=0x04, val=0x0000
1.0D, reg=0x05, val=0x0702
1.0D, reg=0x06, val=0x9700
1.0D, reg=0x07, val=0x0029
1.0D, reg=0x08, val=0x0c02
1.0D, reg=0x09, val=0x0071
1.8 , reg=0x00, val=0xc690
1.8 , reg=0x01, val=0x0d06
1.8 , reg=0x02, val=0xcb12
1.8 , reg=0x03, val=0x5370
1.8 , reg=0x04, val=0x0000
1.8 , reg=0x05, val=0x0702
1.8 , reg=0x06, val=0xb000
1.8 , reg=0x07, val=0x0029
1.8 , reg=0x08, val=0x0c02
1.8 , reg=0x09, val=0x0071
1.5 , reg=0x00, val=0xc690
1.5 , reg=0x01, val=0x0d06
1.5 , reg=0x02, val=0xcb12
1.5 , reg=0x03, val=0x5370
1.5 , reg=0x04, val=0x0000
1.5 , reg=0x05, val=0x0702
1.5 , reg=0x06, val=0xb000
1.5 , reg=0x07, val=0x0029
1.5 , reg=0x08, val=0x0c02
1.5 , reg=0x09, val=0x0071
1.0A, reg=0x00, val=0xc690
1.0A, reg=0x01, val=0x0d06
1.0A, reg=0x02, val=0xcb12
1.0A, reg=0x03, val=0x5370
1.0A, reg=0x04, val=0x0000
1.0A, reg=0x05, val=0x0702
1.0A, reg=0x06, val=0xb000
1.0A, reg=0x07, val=0x0029
1.0A, reg=0x08, val=0x0c02
1.0A, reg=0x09, val=0x0071
pmc_init:PMC using DQM mode
Board IP address                  : 192.168.1.1:ffffff00  
Host IP address                   : 192.168.1.2  
Gateway IP address                : 192.168.1.2  
Run from flash/host/tftp (f/h/c)  : f  
Default host run file name        : f  
Default host flash file name      : f  
Boot delay (0-9 seconds)          : 1  
Boot image (0=latest, 1=previous) : 1  
Default host ramdisk file name    : 1  
Default ramdisk store address     :   
Default DTB file name             : bcm963xx_fs_kernel  
Board Id                          : TY968560D9CT  
Number of MAC Addresses (1-64)    : 11  
Base MAC Address                  : c4:a1:51:0f:16:d2  
PSI Size (1-512) KBytes           : 24  
Enable Backup PSI [0|1]           : 0  
System Log Size (0-256) KBytes    : 0  
Auxillary File System Size Percent: 0  
RNR_TBLS memory allocation (8-13) (MB) : 8  
FPM_POOL memory allocation (MB)   : 32  
DHD 0 memory allocation (MB)      : 0  
DHD 1 memory allocation (MB)      : 0  
DHD 2 memory allocation (MB)      : 0  
WLan Feature                      : 0x00  
Voice Board Configuration (0-2)   : SI32192_ISI_CB  
Partition 1 Size (MB)             : 128M  
Partition 2 Size (MB)             : 0M  
Partition 3 Size (MB)             : 0M  
Partition 4 Size (MB) (Data)      : 4M 

*** Press 'ty' to stop auto run (1 seconds) ***
Auto run second count down: 110
Booting from previous image (address 0x03e00000, flash offset 0x03e00000) ...
ubi_find_file: got vmlinux.lz  size 2817099
Decompression LZMA Image OK!
Entry at 0x0000000000080000
Starting program at 0x0000000000080000
ubi_find_file: got 96856.dtb  size 2905
/memory = 0x20000000 bytes @ 0x0
Appending CFE version to dtb, ret:0
Appending NVRAM to dtb, ret:0
Booting Linux on physical CPU 0x0
Initializing cgroup subsys cpuset
Initializing cgroup subsys cpu
Initializing cgroup subsys cpuacct
Linux version 4.1.51 (publisher@publisher.rd.scty) (gcc version 5.5.0 (Buildroot 2017.11.1) ) #2 SMP PREEMPT Wed Jan 20 16:46:32 CST 2021
CPU: AArch64 Processor [420f1000] revision 0
Detected VIPT I-cache on CPU0
alternatives: enabling workaround for ARM erratum 845719
PERCPU: Embedded 16 pages/cpu @ffffffc01ffd5000 s24792 r8192 d32552 u65536
Built 1 zonelists in Zone order, mobility grouping on.  Total pages: 118944
Kernel command line: coherent_pool=4M cpuidle_sysfs_switch pci=pcie_bus_safe
PID hash table entries: 2048 (order: 2, 16384 bytes)
Dentry cache hash table entries: 65536 (order: 7, 524288 bytes)
Inode-cache hash table entries: 32768 (order: 6, 262144 bytes)
Memory: 456452K/483328K available (4723K kernel code, 1053K rwdata, 1912K rodata, 212K init, 444K bss, 26876K reserved, 0K cma-reserved)
Virtual kernel memory layout:
    vmalloc : 0xffffff8000000000 - 0xffffffbdbfff0000   (   246 GB)
    vmemmap : 0xffffffbdc0000000 - 0xffffffbfc0000000   (     8 GB maximum)
              0xffffffbdc0000000 - 0xffffffbdc0800000   (     8 MB actual)
    fixed   : 0xffffffbffabfd000 - 0xffffffbffac00000   (    12 KB)
    PCI I/O : 0xffffffbffae00000 - 0xffffffbffbe00000   (    16 MB)
    modules : 0xffffffbffc000000 - 0xffffffc000000000   (    64 MB)
    memory  : 0xffffffc000000000 - 0xffffffc020000000   (   512 MB)
      .init : 0xffffffc0006fc000 - 0xffffffc000731000   (   212 KB)
      .text : 0xffffffc000080000 - 0xffffffc0006fb694   (  6638 KB)
      .data : 0xffffffc000732000 - 0xffffffc000839620   (  1054 KB)
Preemptible hierarchical RCU implementation.
	RCU restricting CPUs from NR_CPUS=4 to nr_cpu_ids=2.
RCU: Adjusting geometry for rcu_fanout_leaf=16, nr_cpu_ids=2
NR_IRQS:64 nr_irqs:64 0
Architected cp15 timer(s) running at 50.00MHz (phys).
clocksource arch_sys_counter: mask: 0xffffffffffffff max_cycles: 0xb8812736b, max_idle_ns: 440795202655 ns
sched_clock: 56 bits at 50MHz, resolution 20ns, wraps every 4398046511100ns
BRCM Legacy Drivers' Helper, all legacy drivers' IO memories/interrupts should be remapped here
     Remapping interrupts...
             hwirq      virq
               61         5
               64         6
               65         7
              125         8
               92         9
               93        10
               94        11
               43        12
               44        13
               45        14
               46        15
              213        16
              214        17
              215        18
              216        19
              217        20
              218        21
              219        22
              220        23
               70        24
              116        25
              131        26
              130        27
              137        28
              138        29
              139        30
              160        31
              161        32
              162        33
              163        34
              164        35
              165        36
              166        37
              167        38
              168        39
              169        40
              170        41
              171        42
              172        43
              173        44
              174        45
              175        46
              176        47
              177        48
              178        49
              179        50
              180        51
              181        52
              182        53
              183        54
              184        55
              185        56
              186        57
              187        58
              188        59
              189        60
              190        61
              191        62
              146        63
              153        64
              156        65
              157        66
              154        67
              155        68
     Remapping IO memories...
             phys              virt          size
       0000000080180000  ffffff8000040000  00024000
       00000000ffb00000  ffffff8000008000  00006000
       00000000ffb20000  ffffff8000002000  00001000
       0000000082000000  ffffff8000080000  01000000
       0000000083000000  ffffff8000010000  00001000
       00000000ff800000  ffffff8000014000  00003000
       00000000ff854000  ffffff8000012000  00001000
       00000000ff858000  ffffff8000018000  00004000
       00000000ffe00000  ffffff8001100000  00100000
       00000000ff860000  ffffff8000020000  00002000
       0000000083058600  ffffff800001e600  00000100
       0000000082db2000  ffffff8000024000  00001000
       0000000082db4000  ffffff8000030000  0000e000
       000000008000c000  ffffff8000028000  00003fff
       000000008300c000  ffffff8000026000  00001000
       0000000083028000  ffffff800002e000  00001000
       0000000083020000  ffffff8000066000  00001000
       0000000083038000  ffffff8000068000  00001000
       0000000083058000  ffffff800006a000  00001000
       0000000083064000  ffffff800006c000  00001000
       0000000083068000  ffffff800006e000  00001000
       0000000083080000  ffffff8000070000  00001000
       0000000083088000  ffffff8000072000  00001000
       00000000830a0000  ffffff8000074000  00001000
       00000000830a4000  ffffff8000076000  00001000
       00000000830ac000  ffffff8000078000  00001000
       00000000810a0000  ffffff800007a000  00001000
       0000000081060000  ffffff800007c000  00003000
console [ttyS0] enabled
Calibrating delay loop (skipped), value calculated using timer frequency.. 100.00 BogoMIPS (lpj=500000)
pid_max: default: 32768 minimum: 301
Mount-cache hash table entries: 1024 (order: 1, 8192 bytes)
Mountpoint-cache hash table entries: 1024 (order: 1, 8192 bytes)
--Kernel Config--
  SMP=1
  PREEMPT=1
  DEBUG_SPINLOCK=0
  DEBUG_MUTEXES=0
Initializing cgroup subsys blkio
Initializing cgroup subsys memory
Initializing cgroup subsys devices
Initializing cgroup subsys freezer
creating mapping for reserved memory phys 0x0e000000 virt 0xffffffc00e000000 size 0x02000000 for fpm_pool
creating mapping for reserved memory phys 0x0d800000 virt 0xffffffc00d800000 size 0x00800000 for rnr_tbls
pmc_init:PMC using DQM mode
Successfully retrieved NVRAM data from dtb
cfe-v: 1.0.38-163.156
CPU1: Booted secondary processor
Detected VIPT I-cache on CPU1
Brought up 2 CPUs
SMP: Total of 2 processors activated.
CPU: All CPU(s) started at EL2
alternatives: patching kernel code
devtmpfs: initialized
clocksource jiffies: mask: 0xffffffff max_cycles: 0xffffffff, max_idle_ns: 19112604462750000 ns
futex hash table entries: 512 (order: 3, 32768 bytes)
NET: Registered protocol family 16
cpuidle: using governor ladder
cpuidle: using governor menu
Toggle reset of XRDP core...
Toggle reset of XRDP core...
vdso: 2 pages (1 code @ ffffffc000739000, 1 data @ ffffffc000738000)
DMA: preallocated 4096 KiB pool for atomic allocations
Broadcom Logger v0.1
ACPI: Interpreter disabled.
SCSI subsystem initialized
usbcore: registered new interface driver usbfs
usbcore: registered new interface driver hub
usbcore: registered new device driver usb
bcmhs_spi bcmhs_spi.1: master is unqueued, this is deprecated
skb_free_task created successfully with start budget 256
gbpm_do_work scheduled
BLOG v3.0 Initialized
BLOG Rule v1.0 Initialized
Broadcom IQoS v1.0 initialized
Switched to clocksource arch_sys_counter
pnp: PnP ACPI: disabled
NET: Registered protocol family 2
TCP established hash table entries: 4096 (order: 3, 32768 bytes)
TCP bind hash table entries: 4096 (order: 4, 65536 bytes)
TCP: Hash tables configured (established 4096 bind 4096)
UDP hash table entries: 256 (order: 1, 8192 bytes)
UDP-Lite hash table entries: 256 (order: 1, 8192 bytes)
NET: Registered protocol family 1
squashfs: version 4.0 (2009/01/31) Phillip Lougher
jffs2: version 2.2. (NAND) (SUMMARY)  © 2001-2006 Red Hat, Inc.
fuse init (API version 7.23)
io scheduler noop registered (default)
brd: module loaded
loop: module loaded
nand: device found, Manufacturer ID: 0x2c, Chip ID: 0xda
nand: Micron MT29F2G08ABAGAWP
nand: 256 MiB, SLC, erase size: 128 KiB, page size: 2048, OOB size: 128
bcm63xx_nand ff801800.nand: Adjust timing_1 to 0x6532845b timing_2 to 0x00091e94
bcm63xx_nand ff801800.nand: detected 256MiB total, 128KiB blocks, 2KiB pages, 27B OOB, 8-bit, BCH-8
Bad block table found at page 131008, version 0x01
Bad block table found at page 130944, version 0x01
>>>>> For primary mtd partition rootfs, cferam/vmlinux.lz UBI volume, vmlinux fs mounted as squash fs on UBI <<<<<
Secondary mtd partition rootfs_update detected as UBI for cferam/vmlinux source and squash fs on UBI for vmlinux filesystem
extra max size:8000000
Creating 10 MTD partitions on "brcmnand.0":
0x000003e00000-0x000007b00000 : "rootfs"
0x000000100000-0x000003e00000 : "rootfs_update"
0x00000fb00000-0x00000ff00000 : "data"
0x000000000000-0x000000100000 : "nvram"
0x000000100000-0x000003e00000 : "image_update"
0x000003e00000-0x000007b00000 : "image"
0x000007b00000-0x00000fb00000 : "saf"
0x000007b00000-0x000008700000 : "frwk1"
0x000008700000-0x000009300000 : "frwk2"
0x000009300000-0x00000fb00000 : "apps"
PPP generic driver version 2.4.2
PPP BSD Compression module registered
PPP Deflate Compression module registered
PPP MPPE Compression module registered
NET: Registered protocol family 24
usbcore: registered new interface driver cdc_acm
cdc_acm: USB Abstract Control Model driver for USB modems and ISDN adapters
usbcore: registered new interface driver usbserial
usbcore: registered new interface driver ch341
usbserial: USB Serial support registered for ch341-uart
usbcore: registered new interface driver cp210x
usbserial: USB Serial support registered for cp210x
usbcore: registered new interface driver ftdi_sio
usbserial: USB Serial support registered for FTDI USB Serial Device
usbcore: registered new interface driver option
usbserial: USB Serial support registered for GSM modem (1-port)
usbcore: registered new interface driver pl2303
usbserial: USB Serial support registered for pl2303
mousedev: PS/2 mouse device common for all mice
i2c /dev entries driver
usbcore: registered new interface driver usbhid
usbhid: USB HID core driver
brcmboard registered
brcmboard: brcm_board_init entry
set_location_info: init location code:0x2D00
print_rst_status: Last RESET due to POR reset
print_rst_status: RESET reason: 0x00000000
DYING GASP IRQ Initialized and Enabled
map_hw_timer_interrupt,127: interrupt_id 12
map_hw_timer_interrupt,127: interrupt_id 13
map_hw_timer_interrupt,127: interrupt_id 14
map_hw_timer_interrupt,127: interrupt_id 15
id[0]:1
id[1]:1
id[2]:1
id[3]:1
id[4]:1
hw_id:1f
Serial: BCM63XX driver $Revision: 3.00 $
Magic SysRq with Auxilliary trigger char enabled (type ^ h for list of supported commands)
ttyS0 at MMIO 0xff800640 (irq = 6, base_baud = 921600) is a BCM63XX
ttyS1 at MMIO 0xff800660 (irq = 7, base_baud = 921600) is a BCM63XX
i2c-bcm63000 ff802100.i2c: Broadcom BCM96xxx I2C driver
bcm_i2c: prepare_sfp_detection i2c bus 0 sfp detection using interrupt on gpio 23
bcm_i2c: probe_sfp_sff i2c device at address 0x50 detected
bcm_i2c: probe_sfp_sff i2c device at address 0x51 detected
Opticaldet: optical module detected on i2c bus 0:
Opticaldet: Illegal TRX type 255

Optical detection module loaded.
GACT probability NOT on
Mirror/redirect action on
u32 classifier
    input device check on
    Actions configured
NET: Registered protocol family 10
sit: IPv6 over IPv4 tunneling driver
ip6_gre: GRE over IPv6 tunneling driver
NET: Registered protocol family 17
bridge: automatic filtering via arp/ip/ip6tables has been deprecated. Update your scripts to load br_netfilter if you need this.
Ebtables v2.0 registered
ebt_time registered
ebt_ftos registered
ebt_wmm_mark registered
L2TP core: blog_l2tp_rcv_check 
l2tp_core: L2TP core driver, V2.0
l2tp_ppp: PPPoL2TP kernel driver, V2.0
8021q: 802.1Q VLAN Support v1.8
ubi0: attaching mtd0
ubi0: scanning is finished
ubi0: attached mtd0 (name "rootfs", size 61 MiB)
ubi0: PEB size: 131072 bytes (128 KiB), LEB size: 126976 bytes
ubi0: min./max. I/O unit sizes: 2048/2048, sub-page size 2048
ubi0: VID header offset: 2048 (aligned 2048), data offset: 4096
ubi0: good PEBs: 488, bad PEBs: 0, corrupted PEBs: 0
ubi0: user volume: 4, internal volumes: 1, max. volumes count: 128
ubi0: max/mean erase counter: 1/0, WL threshold: 4096, image sequence number: 81591078
ubi0: available PEBs: 0, total reserved PEBs: 488, PEBs reserved for bad PEB handling: 1
ubi0: background thread "ubi_bgt0d" started, PID 384
block ubiblock0_0: created from ubi0:0(rootfs_ubifs)VFS: Mounted root (squashfs filesystem) readonly on device 254:0.
devtmpfs: mounted
Freeing unused kernel memory: 212K
init: Console is alive
kmodloader: loading kernel modules from /etc/modules-boot.d/*
kmodloader: done loading kernel modules from /etc/modules-boot.d/*
init: - preinit -
random: jshn urandom read with 0 bits of entropy available
Press the [f] key and hit [enter] to enter failsafe mode
Press the [1], [2], [3] or [4] key and hit [enter] to select the debug level
