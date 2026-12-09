loadb n 0x04000000 192.168.1.2:Image.v118

Loading 192.168.1.2:Image.v118 ...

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

Loading Environment from nowhere...
Loading Environment from nowhere... OK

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

[    0.025523] Mount-cache hash table entries: 1024 (order: 1, 8192 bytes, linear)

[    0.032715] Mountpoint-cache hash table entries: 1024 (order: 1, 8192 bytes, linear)

[    0.043106] rcu: Hierarchical SRCU implementation.

[    0.047787] rcu: 	Max phase no-delay instances is 1000.

[    0.053315] smp: Bringing up secondary CPUs ...

[    0.058022] Detected VIPT I-cache on CPU1

[    0.058092] CPU1: Booted secondary processor 0x0000000001 [0x420f1000]

[    0.058163] smp: Brought up 1 node, 2 CPUs

[    0.072609] SMP: Total of 2 processors activated.

[    0.077275] CPU: All CPU(s) started at EL1

[    0.081343] CPU features: detected: 32-bit EL0 Support

[    0.086434] CPU features: detected: CRC32 instructions

[    0.091554] alternatives: applying system-wide alternatives

[    0.097169] CPU features: emulated: Privileged Access Never (PAN) using TTBR0_EL1 switching

[    0.105642] Memory: 426864K/524288K available (7680K kernel code, 798K rwdata, 2056K rodata, 16512K init, 277K bss, 95576K reserved, 0K cma-reserved)

[    0.120370] futex hash table entries: 512 (order: 3, 32768 bytes, linear)

[    0.127094] 25888 pages in range for non-PLT usage

[    0.127098] 517408 pages in range for PLT usage

[    0.132945] pinctrl core: initialized pinctrl subsystem

[    0.143427] NET: Registered PF_NETLINK/PF_ROUTE protocol family

[    0.149843] DMA: preallocated 4096 KiB GFP_KERNEL pool for atomic allocations

[    0.157194] DMA: preallocated 4096 KiB GFP_KERNEL|GFP_DMA pool for atomic allocations

[    0.165219] DMA: preallocated 4096 KiB GFP_KERNEL|GFP_DMA32 pool for atomic allocations

[    0.173375] ASID allocator initialised with 65536 entries

[    0.179001] /axi@81000000/interrupt-controller@1000: Fixed dependency cycle(s) with /axi@81000000/interrupt-controller@1000

[    0.201309] cryptd: max_cpu_qlen set to 1000

[    0.207875] clocksource: Switched to clocksource arch_sys_counter

[    0.215446] NET: Registered PF_INET protocol family

[    0.220321] IP idents hash table entries: 8192 (order: 4, 65536 bytes, linear)

[    0.228529] tcp_listen_portaddr_hash hash table entries: 256 (order: 0, 4096 bytes, linear)

[    0.236758] Table-perturb hash table entries: 65536 (order: 6, 262144 bytes, linear)

[    0.244451] TCP established hash table entries: 4096 (order: 3, 32768 bytes, linear)

[    0.252160] TCP bind hash table entries: 4096 (order: 5, 131072 bytes, linear)

[    0.259400] TCP: Hash tables configured (established 4096 bind 4096)

[    0.265834] MPTCP token hash table entries: 512 (order: 2, 12288 bytes, linear)

[    0.273117] UDP hash table entries: 256 (order: 1, 8192 bytes, linear)

[    0.279548] UDP-Lite hash table entries: 256 (order: 1, 8192 bytes, linear)

[    0.286693] NET: Registered PF_UNIX/PF_LOCAL protocol family

[    0.292272] PCI: CLS 0 bytes, default 64

[    0.308006] workingset: timestamp_bits=46 max_order=17 bucket_order=0

[    0.314795] squashfs: version 4.0 (2009/01/31) Phillip Lougher

[    0.320593] jffs2: version 2.2 (NAND) (SUMMARY) (LZMA) (RTIME) (CMODE_PRIORITY) (c) 2001-2006 Red Hat, Inc.

[    0.333723] bcm-pmb ffb20100.power-controller: bcm6856 pmb cfg=0x10003f14 num_regs=256

[    0.342199] ff800640.serial: ttyS0 at MMIO 0xff800640 (irq = 14, base_baud = 6250000) is a bcm63xx_uart
�[    0.351523] printk: legacy console [ttyS0] enabled

[    0.351523] printk: legacy console [ttyS0] enabled

[    0.360971] printk: legacy bootconsole [bcm63xx_uart0] disabled

[    0.360971] printk: legacy bootconsole [bcm63xx_uart0] disabled

[    0.374222] nand: device found, Manufacturer ID: 0x2c, Chip ID: 0xda

[    0.380484] nand: Micron MT29F2G08ABAGAWP

[    0.384440] nand: 256 MiB, SLC, erase size: 128 KiB, page size: 2048, OOB size: 128

[    0.392075] bcmbca_nand ff801800.nand-controller: detected 256MiB total, 128KiB blocks, 2KiB pages, 27B OOB, 8-bit, BCH-8

[    0.403603] Bad block table found at page 131008, version 0x01

[    0.410247] Bad block table found at page 130944, version 0x01

[    0.416208] 5 fixed-partitions partitions found on MTD device brcmnand.0

[    0.422792] Creating 5 MTD partitions on "brcmnand.0":

[    0.427889] 0x000000000000-0x000000100000 : "nvram"

[    0.433345] 0x000000100000-0x000003e00000 : "rootfs_update"

[    0.439105] 0x000003e00000-0x000007b00000 : "rootfs"

[    0.444210] mtd: setting mtd2 (rootfs) as root device

[    0.449163] 0x000007b00000-0x00000fb00000 : "saf"

[    0.454320] 0x00000fb00000-0x00000ff00000 : "data"

[    0.461816] ------------[ cut here ]------------

[    0.466331] memremap attempted on ram 0x0000000000010000 size: 0x8000

[    0.472772] WARNING: CPU: 1 PID: 1 at memremap+0x208/0x210

[    0.478169] Modules linked in:

[    0.481194] CPU: 1 UID: 0 PID: 1 Comm: swapper/0 Not tainted 6.12.120 #0

[    0.487843] Hardware name: Tianyi TEWA-1000G (BCM6856) (DT)

[    0.493374] pstate: 60400005 (nZCv daif +PAN -UAO -TCO -DIT -SSBS BTYPE=--)

[    0.500285] pc : memremap+0x208/0x210

[    0.503914] lr : memremap+0x208/0x210

[    0.507543] sp : ffffffc081afbb20

[    0.510826] x29: ffffffc081afbb20 x28: 0000000000000000 x27: 0000000000000000

[    0.517911] x26: 0000000000000000 x25: ffffffc0809f5768 x24: ffffff8005e91428

[    0.524995] x23: 0000000000000004 x22: ffffff800066e410 x21: 0000000000008000

[    0.532080] x20: 0000000000000000 x19: 0000000000000004 x18: ffffffc0819dca48

[    0.539165] x17: 000000001be4fc87 x16: 00000000625eccda x15: 0000000000000072

[    0.546250] x14: ffffffc081afb910 x13: 00000000ffffffea x12: ffffffc081a349f0

[    0.553334] x11: ffffffc0819dca48 x10: ffffffc081a34a48 x9 : 0000000000000001

[    0.560419] x8 : 0000000000000001 x7 : 0000000000017fe8 x6 : c0000000ffffefff

[    0.567504] x5 : 0000000000057fa8 x4 : 0000000000000000 x3 : ffffffc081afb910

[    0.574590] x2 : ffffffc0819dc978 x1 : ffffffc0819dc978 x0 : 0000000000000039

[    0.581674] Call trace:

[    0.584094]  memremap+0x208/0x210

[    0.587376]  devm_memremap+0x60/0xc4

[    0.590919]  bcm6856_xrdp_probe+0x2a4/0x4c8

[    0.595066]  platform_probe+0x68/0xd8

[    0.598695]  really_probe+0xbc/0x2bc

[    0.602237]  __driver_probe_device+0x80/0x14c

[    0.606557]  driver_probe_device+0x40/0xf0

[    0.610618]  __driver_attach+0x94/0x180

[    0.614419]  bus_for_each_dev+0x64/0xb8

[    0.618222]  driver_attach+0x24/0x3c

[    0.621763]  bus_add_driver+0xe4/0x20c

[    0.625479]  driver_register+0x68/0x124

[    0.629280]  __platform_driver_register+0x24/0x30

[    0.633946]  bcm6856_xrdp_driver_init+0x1c/0x28

[    0.638439]  do_one_initcall+0x50/0x210

[    0.642241]  kernel_init_freeable+0x240/0x29c

[    0.646561]  kernel_init+0x20/0x120

[    0.650017]  ret_from_fork+0x10/0x20

[    0.653559] ---[ end trace 0000000000000000 ]---

[    0.658154] bcm6856-xrdp-eth 82c00000.ethernet: XRDP: CFE low TX window 00010000 not mapped (-6); publish stays in the coherent buffer

[    0.670153] bcm6856-xrdp-eth 82c00000.ethernet: XRDP CPU-TX frame buffer: phys=0x0000000005f28000 slot=0 cfe_window=unavailable

[    0.681562] bcm6856-xrdp-eth 82c00000.ethernet (unnamed net_device) (uninitialized): netif_napi_add_weight() called with weight 256

[    0.693676] bcm6856-xrdp-eth 82c00000.ethernet: BCM6856 XRDP eth0 registered (v1.0.18, BE RX descriptors, CPU-TX 8-slot ring + 82c00800 handshake, autoprobe tx_fmt=0)

[    0.708454] i2c_dev: i2c /dev entries driver

[    0.712820] brcmstb-i2c ff802100.i2c: leaving current clock-frequency @ 375000Hz

[    0.720222] brcmstb-i2c ff802100.i2c: i2c0@100000hz registered in interrupt mode

[    0.728244] NET: Registered PF_INET6 protocol family

[    0.734017] Segment Routing with IPv6

[    0.737603] In-situ OAM (IOAM) with IPv6

[    0.741522] NET: Registered PF_PACKET protocol family

[    0.746545] 8021q: 802.1Q VLAN Support v1.8

[    0.761744] bcm-pmb ffb20100.power-controller: power_on_device bus=0 dev=4 caps=0x404 zones=4

[    0.770325] bcm-pmb ffb20100.power-controller: zone 0 dev=4 before=0xca4e1920 after=0x2c001920

[    0.778953] bcm-pmb ffb20100.power-controller: zone 1 dev=4 before=0xca4e1920 after=0x2c001920

[    0.787569] bcm-pmb ffb20100.power-controller: zone 2 dev=4 before=0xca4e1920 after=0x2c001920

[    0.796188] bcm-pmb ffb20100.power-controller: zone 3 dev=4 before=0xca4e1920 after=0x2c001920

[    0.804722] brcmstb-usb-phy 8000c200.usb-phy: Clock not found in Device Tree

[    0.811846] brcmstb-usb-phy 8000c200.usb-phy: USB3.0 clock not found in Device Tree

[    0.819391] brcmstb-usb-phy 8000c200.usb-phy: Suspend Clock not found in Device Tree

[    0.827071] brcmstb-usb-phy 8000c200.usb-phy: Wake interrupt missing, system wake not supported

[    0.836021] bcm-pmb ffb20100.power-controller: zone 0 dev=7 before=0xca4e1924 after=0x2c001924

[    0.844517] brcm-pcie 80040000.pcie: host bridge /pcie@80040000 ranges:

[    0.851085] brcm-pcie 80040000.pcie:      MEM 0x0090000000..0x009fffffff -> 0x0090000000

[    0.859115] brcm-pcie 80040000.pcie:   IB MEM 0x0000000000..0x001fffffff -> 0x0000000000

[    0.867180] brcm-pcie 80040000.pcie: bcm6856 pre-setup: rev=0x0321

[    0.873281] brcm-pcie 80040000.pcie: bcm6856 pre-setup: ctrl=0x00000000 status=0x0001e08f misc=0x00160000 linkcap=0x00315e12

[    0.884841] brcm-pcie 80040000.pcie: bcm6856: INTx unmask: 0x940c=0x00000000 0x9114=0x00000000

[    0.893379] brcm-pcie 80040000.pcie: bcm6856 post-setup: rev=0x0321 ctrl=0x00000000 status=0x0001e08f misc=0x70263480 linkcap=0x00315e12 rgr1(0x9210)=0x00000000

[    0.907730] brcm-pcie 80040000.pcie: PCI host bridge to bus 0000:00

[    0.913898] pci_bus 0000:00: root bus resource [bus 00-ff]

[    0.919337] pci_bus 0000:00: root bus resource [mem 0x90000000-0x9fffffff]

[    0.926176] pci 0000:00:00.0: [14e4:6856] type 01 class 0x060400 PCIe Root Port

[    0.933428] pci 0000:00:00.0: PCI bridge to [bus 00]

[    0.938345] pci 0000:00:00.0:   bridge window [mem 0x00000000-0x000fffff]

[    0.945076] pci 0000:00:00.0:   bridge window [mem 0x00000000-0x000fffff 64bit pref]

[    0.952805] pci 0000:00:00.0: PME# supported from D0 D3hot

[    0.958503] pci 0000:00:00.0: bridge configuration invalid ([bus 00-00]), reconfiguring

[    1.077877] brcm-pcie 80040000.pcie: clkreq-mode set to default

[    1.083686] brcm-pcie 80040000.pcie: link up, 5.0 GT/s PCIe x1 (!SSC)

[    1.090113] pci 0000:01:00.0: [14e4:4360] type 00 class 0x028000 PCIe Endpoint

[    1.097264] pci 0000:01:00.0: BAR 0 [mem 0x00000000-0x00007fff 64bit]

[    1.103765] pci 0000:01:00.0: supports D1 D2

[    1.108087] pci_bus 0000:01: busn_res: [bus 01-ff] end is updated to 01

[    1.114598] pci 0000:00:00.0: bridge window [mem 0x90000000-0x900fffff]: assigned

[    1.122019] pci 0000:01:00.0: BAR 0 [mem 0x90000000-0x90007fff 64bit]: assigned

[    1.129282] pci 0000:00:00.0: PCI bridge to [bus 01]

[    1.134195] pci 0000:00:00.0:   bridge window [mem 0x90000000-0x900fffff]

[    1.140941] pci_bus 0000:00: resource 4 [mem 0x90000000-0x9fffffff]

[    1.147154] pci_bus 0000:01: resource 1 [mem 0x90000000-0x900fffff]

[    1.153381] pci 0000:00:00.0: Max Payload Size set to  512/ 512 (was  128), Max Read Rq  512

[    1.161768] pci 0000:01:00.0: Max Payload Size set to  512/ 512 (was  128), Max Read Rq  512

[    1.170279] pcieport 0000:00:00.0: enabling device (0000 -> 0002)

[    1.176345] pcieport 0000:00:00.0: PME: Signaling with IRQ 16

[    1.182404] bcm-pmb ffb20100.power-controller: zone 0 dev=8 before=0xca4e1924 after=0x2c001924

[    1.190905] brcm-pcie 80050000.pcie: host bridge /pcie@80050000 ranges:

[    1.197465] brcm-pcie 80050000.pcie:      MEM 0x00a0000000..0x00afffffff -> 0x00a0000000

[    1.205506] brcm-pcie 80050000.pcie:   IB MEM 0x0000000000..0x001fffffff -> 0x0000000000

[    1.213562] brcm-pcie 80050000.pcie: bcm6856 pre-setup: rev=0x0321

[    1.219666] brcm-pcie 80050000.pcie: bcm6856 pre-setup: ctrl=0x00000000 status=0x0001e08f misc=0x00160000 linkcap=0x00315e12

[    1.231227] brcm-pcie 80050000.pcie: bcm6856: INTx unmask: 0x940c=0x00000000 0x9114=0x00000000

[    1.239717] brcm-pcie 80050000.pcie: bcm6856 post-setup: rev=0x0321 ctrl=0x00000000 status=0x0001e08f misc=0x70263480 linkcap=0x00315e12 rgr1(0x9210)=0x00000000

[    1.254043] brcm-pcie 80050000.pcie: PCI host bridge to bus 0001:00

[    1.260203] pci_bus 0001:00: root bus resource [bus 00-ff]

[    1.265635] pci_bus 0001:00: root bus resource [mem 0xa0000000-0xafffffff]

[    1.272482] pci 0001:00:00.0: [14e4:6856] type 01 class 0x060400 PCIe Root Port

[    1.279729] pci 0001:00:00.0: PCI bridge to [bus 00]

[    1.284645] pci 0001:00:00.0:   bridge window [mem 0x00000000-0x000fffff]

[    1.291388] pci 0001:00:00.0:   bridge window [mem 0x00000000-0x000fffff 64bit pref]

[    1.299102] pci 0001:00:00.0: PME# supported from D0 D3hot

[    1.304823] pci 0001:00:00.0: bridge configuration invalid ([bus 00-00]), reconfiguring

[    1.427875] brcm-pcie 80050000.pcie: clkreq-mode set to default

[    1.433675] brcm-pcie 80050000.pcie: link up, 2.5 GT/s PCIe x1 (!SSC)

[    1.440101] pci 0001:01:00.0: [14e4:a8db] type 00 class 0x028000 PCIe Endpoint

[    1.447256] pci 0001:01:00.0: BAR 0 [mem 0x00000000-0x00007fff 64bit]

[    1.453672] pci 0001:01:00.0: enabling Extended Tags

[    1.458649] pci 0001:01:00.0: supports D1 D2

[    1.462948] pci_bus 0001:01: busn_res: [bus 01-ff] end is updated to 01

[    1.469463] pci 0001:00:00.0: bridge window [mem 0xa0000000-0xa00fffff]: assigned

[    1.476876] pci 0001:01:00.0: BAR 0 [mem 0xa0000000-0xa0007fff 64bit]: assigned

[    1.484145] pci 0001:00:00.0: PCI bridge to [bus 01]

[    1.489063] pci 0001:00:00.0:   bridge window [mem 0xa0000000-0xa00fffff]

[    1.495797] pci_bus 0001:00: resource 4 [mem 0xa0000000-0xafffffff]

[    1.502020] pci_bus 0001:01: resource 1 [mem 0xa0000000-0xa00fffff]

[    1.508243] pci 0001:00:00.0: Max Payload Size set to  128/ 512 (was  128), Max Read Rq  512

[    1.516625] pci 0001:01:00.0: Max Payload Size set to  128/ 128 (was  128), Max Read Rq  512

[    1.525126] pcieport 0001:00:00.0: enabling device (0000 -> 0002)

[    1.531178] pcieport 0001:00:00.0: PME: Signaling with IRQ 17

[    1.537351] ubi0: attaching mtd2

[    1.736414] ubi0: scanning is finished

[    1.744823] ubi0 warning: ubi_eba_init: cannot reserve enough PEBs for bad PEB handling, reserved 1, need 40

[    1.788289] ubi0: attached mtd2 (name "rootfs", size 61 MiB)

[    1.793836] ubi0: PEB size: 131072 bytes (128 KiB), LEB size: 126976 bytes

[    1.800663] ubi0: min./max. I/O unit sizes: 2048/2048, sub-page size 2048

[    1.807397] ubi0: VID header offset: 2048 (aligned 2048), data offset: 4096

[    1.814313] ubi0: good PEBs: 488, bad PEBs: 0, corrupted PEBs: 0

[    1.820273] ubi0: user volume: 4, internal volumes: 1, max. volumes count: 128

[    1.827440] ubi0: max/mean erase counter: 1/0, WL threshold: 4096, image sequence number: 81591078

[    1.836343] ubi0: available PEBs: 0, total reserved PEBs: 488, PEBs reserved for bad PEB handling: 1

[    1.845422] ubi0: background thread "ubi_bgt0d" started, PID 300

[    1.845501] clk: Disabling unused clocks

[    1.855267] PM: genpd: Disabling unused power domains

[    1.866203] Freeing unused kernel memory: 16512K

[    1.870806] Run /init as init process

[    1.874358]   with arguments:

[    1.877295]     /init

[    1.879548]     cpuidle_sysfs_switch

[    1.883085]   with environment:

[    1.886195]     HOME=/

[    1.888531]     TERM=linux

[    2.047761] init: Console is alive

[    2.056189] kmodloader: loading kernel modules from /etc/modules-boot.d/*

[    2.071545] usbcore: registered new interface driver usbfs

[    2.076965] usbcore: registered new interface driver hub

[    2.082288] usbcore: registered new device driver usb

[    2.088115] gpio_button_hotplug: loading out-of-tree module taints kernel.

[    2.102601] ehci-platform 8000c300.usb: EHCI Host Controller

[    2.108195] ehci-platform 8000c300.usb: new USB bus registered, assigned bus number 1

[    2.108207] ehci-platform 8000c500.usb: EHCI Host Controller

[    2.116017] ehci-platform 8000c300.usb: irq 18, io mem 0x8000c300

[    2.121586] ehci-platform 8000c500.usb: new USB bus registered, assigned bus number 2

[    2.135460] ehci-platform 8000c500.usb: irq 19, io mem 0x8000c500

[    2.137875] ehci-platform 8000c300.usb: USB 2.0 started, EHCI 1.00

[    2.148012] hub 1-0:1.0: USB hub found

[    2.151714] hub 1-0:1.0: 1 port detected

[    2.157896] ehci-platform 8000c500.usb: USB 2.0 started, EHCI 1.00

[    2.164333] hub 2-0:1.0: USB hub found

[    2.168042] hub 2-0:1.0: 1 port detected

[    2.174773] ohci-platform 8000c400.usb: Generic Platform OHCI controller

[    2.178003] ohci-platform 8000c600.usb: Generic Platform OHCI controller

[    2.181416] ohci-platform 8000c400.usb: new USB bus registered, assigned bus number 3

[    2.188037] ohci-platform 8000c600.usb: new USB bus registered, assigned bus number 4

[    2.195872] ohci-platform 8000c400.usb: irq 20, io mem 0x8000c400

[    2.203625] ohci-platform 8000c600.usb: irq 21, io mem 0x8000c600

[    2.272348] hub 4-0:1.0: USB hub found

[    2.276064] hub 4-0:1.0: 1 port detected

[    2.280528] hub 3-0:1.0: USB hub found

[    2.284227] hub 3-0:1.0: 1 port detected

[    2.296353] xhci-hcd 8000d000.usb: xHCI Host Controller

[    2.301513] xhci-hcd 8000d000.usb: new USB bus registered, assigned bus number 5

[    2.308932] xhci-hcd 8000d000.usb: USB2 root hub has no ports

[    2.314560] xhci-hcd 8000d000.usb: Host supports USB 3.0 SuperSpeed

[    2.320798] xhci-hcd 8000d000.usb: hcc params 0x0250f17d hci version 0x100 quirks 0x0000000000000010

[    2.329901] xhci-hcd 8000d000.usb: irq 22, io mem 0x8000d000

[    2.335669] usb usb5: We don't know the algorithms for LPM for this host, disabling LPM.

[    2.344034] hub 5-0:1.0: USB hub found

[    2.347728] hub 5-0:1.0: 1 port detected

[    2.352590] kmodloader: done loading kernel modules from /etc/modules-boot.d/*

[    2.368375] init: - preinit -

[    7.547881] random: crng init done

Cannot parse config file '/etc/fw_env.config': No such file or directory

Failed to find NVMEM device

[    7.610230] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 PROBE feed-obj@0116c9b8: id=16 valid=1 entries=512 esz=8 maxf=2048 type=2 mem=01175b80 base=01175a18 ri=57 wi=56

[    7.626054] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 PROBE cpuring-obj@0116c0b8: entries=1024 esz=16 type=0 mem=0127e4c0 base=0127e368 ri=57 wi=57

[    7.640180] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-512: be16 0000 0000 0000  le32 00000000

[    7.650458] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-496: be16 0000 0000 0000  le32 00000000

[    7.660737] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-480: be16 0000 0000 0000  le32 00000000

[    7.671008] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-464: be16 0000 0000 0000  le32 00000000

[    7.681290] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-448: be16 0000 0000 0000  le32 00000000

[    7.691571] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-432: be16 0000 0000 0000  le32 00000000

[    7.701855] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-416: be16 0000 0000 0000  le32 00000000

[    7.712135] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-400: be16 0000 0000 0000  le32 00000000

[    7.722416] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-384: be16 23a1 0000 0000  le32 faafa123

[    7.732697] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-368: be16 0001 0100 0000  le32 00000100

[    7.742979] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-352: be16 40e3 0000 0000  le32 0127e340

[    7.753261] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-336: be16 0000 0000 0000  le32 00000000

[    7.763545] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-320: be16 0000 0000 0000  le32 00000000

[    7.773824] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-304: be16 0000 0000 0000  le32 00000000

[    7.784106] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-288: be16 0000 0000 0000  le32 00000000

[    7.794388] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-272: be16 0000 0000 0000  le32 00000000

[    7.804668] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-256: be16 0000 0000 0000  le32 00000000

[    7.814950] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-240: be16 0000 0000 0000  le32 00000000

[    7.825233] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-224: be16 0000 0000 0000  le32 00000000

[    7.835514] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-208: be16 0000 0000 0000  le32 00000000

[    7.845795] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-192: be16 0000 0000 0000  le32 00000000

[    7.856076] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-176: be16 0000 0000 0000  le32 00000000

[    7.866360] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-160: be16 0000 0000 0000  le32 00000000

[    7.876640] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-144: be16 0000 0000 0000  le32 00000000

[    7.886923] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-128: be16 0000 0000 0000  le32 00000000

[    7.897203] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-112: be16 0000 0000 0000  le32 00000000

[    7.907485] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-096: be16 0000 0000 0000  le32 00000000

[    7.917766] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-080: be16 d824 0000 0100  le32 012824d8

[    7.928048] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-064: be16 90e4 0000 0000  le32 0127e490

[    7.938332] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-048: be16 0000 0000 0000  le32 00000000

[    7.948612] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-032: be16 0000 0000 0000  le32 00000000

[    7.958893] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-016: be16 0000 0000 0000  le32 00000000

[    7.969174] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN done entries=1024 candidates=0 (hints only)

[    7.979456] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 PROBE feed-hdr@01175a18: w00=0119 w02=4480 w06=0100 w08=00154c40 w0c=0000 w0f=00

[    7.992503] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO hdr @82c00800: 01000010 00000100 01010110 00000100

[    8.003563] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot00 VALID w0=10000001 w1=00010000 w2=10010101 w3=00010000 plen=0

[    8.016090] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot01 VALID w0=10020201 w1=00010000 w2=10030301 w3=00010000 plen=0

[    8.028618] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot02 VALID w0=10040401 w1=00010000 w2=10050501 w3=00010000 plen=0

[    8.041146] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot03 empty (raw 00000000 00000000 00000000 00000000)

[    8.052551] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot04 empty (raw 00000000 00000000 00000000 00000000)

[    8.063957] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot05 empty (raw 00000000 00000000 00000000 00000000)

[    8.075361] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot06 empty (raw 00000000 00000000 00000000 00000000)

[    8.086765] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot07 empty (raw 00000000 00000000 00000000 00000000)

[    8.098199] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO done: slots_with_data=3/64 -> Runner IS delivering here; driver should follow PD FIFO

[    8.112254] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000

[    8.126426] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad

[    8.140593] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else

[    8.221889] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v1.0.18, BE descriptors, SBPM TX, xrdp_debug=0)

[    8.232457] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.9 REFILL paddr=011cb4c0 ok=1 fail=0 wr=1 base=01175a18 n=512

[    8.232529] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.9 REFILL paddr=011ec4c0 ok=2 fail=0 wr=2 base=01175a18 n=512

[    8.232553] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.9 REFILL paddr=011f3840 ok=3 fail=0 wr=3 base=01175a18 n=512

[    8.233102] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 56 w0=0 RECOVERED buf=011cb4c0 w1=00000000 plen=0

[    8.233147] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 122 w0=0 RECOVERED buf=011ec4c0 w1=00000000 plen=0

[    8.233161] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 136 w0=0 RECOVERED buf=011f3840 w1=00000000 plen=0

Press the [f] key and hit [enter] to enter failsafe mode

Press the [1], [2], [3] or [4] key and hit [enter] to select the debug level

- generating board file -

[   12.485743] procd: - early -

[   13.002976] procd: - ubus -

[   13.058203] procd: - init -

Please press Enter to activate this console.

[   13.223649] kmodloader: loading kernel modules from /etc/modules.d/*

[   13.314559] bcma-pci-bridge 0000:01:00.0: enabling device (0000 -> 0002)

[   13.321208] bcma-pci-bridge 0000:01:00.0: bus0: Found chip with id 0x4352, rev 0x03 and package 0x01

[   13.330268] bcma-pci-bridge 0000:01:00.0: bus0: Core 0 found: ChipCommon (manuf 0x4BF, id 0x800, rev 0x2B, class 0x0)

[   13.340787] bcma-pci-bridge 0000:01:00.0: bus0: Core 1 found: IEEE 802.11 (manuf 0x4BF, id 0x812, rev 0x2A, class 0x0)

[   13.351423] bcma-pci-bridge 0000:01:00.0: bus0: Core 2 found: ARM CR4 (manuf 0x4BF, id 0x83E, rev 0x02, class 0x0)

[   13.361708] bcma-pci-bridge 0000:01:00.0: bus0: Core 3 found: PCIe Gen2 (manuf 0x4BF, id 0x83C, rev 0x01, class 0x0)

[   13.372152] bcma-pci-bridge 0000:01:00.0: bus0: Core 4 found: USB 2.0 Device (manuf 0x4BF, id 0x81A, rev 0x11, class 0x0)

[   13.414548] bcma-pci-bridge 0000:01:00.0: bus0: Invalid SPROM read from the PCIe card, trying to use fallback SPROM

[   13.424851] unable to fill SPROM for [1:0]

[   13.428910] bcma-pci-bridge 0000:01:00.0: bus0: Using fallback SPROM failed (err -22)

[   13.436685] bcma-pci-bridge 0000:01:00.0: bus0: Failed to get SPROM: -22

[   13.443166] urngd: v1.0.2 started.

[   13.446031] bcma-pci-bridge 0000:01:00.0: bus0: Bus registered

[   13.452634] bcma-pci-bridge 0001:01:00.0: enabling device (0000 -> 0002)

[   13.459257] bcma-pci-bridge 0001:01:00.0: bus1: Found chip with id 43217, rev 0x00 and package 0x08

[   13.468231] bcma-pci-bridge 0001:01:00.0: bus1: Core 0 found: ChipCommon (manuf 0x4BF, id 0x800, rev 0x27, class 0x0)

[   13.478768] bcma-pci-bridge 0001:01:00.0: bus1: Core 1 found: IEEE 802.11 (manuf 0x4BF, id 0x812, rev 0x1E, class 0x0)

[   13.489406] bcma-pci-bridge 0001:01:00.0: bus1: Core 2 found: PCIe (manuf 0x4BF, id 0x820, rev 0x14, class 0x0)

[   13.520013] bcma-pci-bridge 0001:01:00.0: bus1: Bus registered

[   13.527961] bcm6856-gpon-rx: probe begin (v0.4.0-phase1.7-rxonly)

[   13.533981] bcm6856-gpon-rx: TX laser HARD-DISABLED (FORCE_LBE=0000000d TEN=00000000 GEARBOX=00010303 EARLY=07181803 MISCAC2=00000000 MISC_2=00000280 MISC_3=00000000)

[   13.550757] bcm6856-gpon-rx: SerDes RESCAL settle: 2 ms, STATUS0=06c00013 STATUS1=00000010

[   13.558913] bcm6856-gpon-rx: SerDes RX-only subset done (MISC_2=00000286 MISC_3=00000000 RESCAL_CFG=00008000 PLL=00000001)

[   13.569882] bcm6856-gpon-rx: SKIPPED vendor steps 10-12 (writePONSerdesReg x95 / rx_pi_spacing / rx_sigdet_dis): transport and values unconfirmed, TX-reachable -- not replayed

[   13.585439] bcm6856-gpon-rx: TX laser HARD-DISABLED (FORCE_LBE=0000000d TEN=00000000 GEARBOX=00010303 EARLY=07181803 MISCAC2=00000000 MISC_2=00000286 MISC_3=00000000)

[   13.600198] bcm6856-gpon-rx: serdes_rx_45=0 -> B-class 45-step subset NOT applied (default)

[   13.608496] bcm6856-gpon-rx: RX enabled (RCVR_CONFIG=00000060 LOF_PARAMS=00000022 RCVR_STATUS=00000001 LOF=1)

[   13.618609] (NULL device *): Direct firmware load for brcm/bcm6856_pon_fw_0.bin failed with error -2

[   13.627611] (NULL device *): Falling back to sysfs fallback for: brcm/bcm6856_pon_fw_0.bin

[   13.644788] bcm6856-gpon-rx: firmware brcm/bcm6856_pon_fw_0.bin not present (r=-12); RX-only needs no FW

[   13.654191] bcm6856-gpon-rx: loaded RX-ONLY (5 hardware TX fuses verified; no upstream code)

[   13.664435] Loading modules backported from Linux version v6.18.55-0-g725bd2f3c

[   13.671669] Backport generated by backports.git 0c0df20

[   13.683878] usbcore: registered new interface driver cdc_ether

[   13.690789] usbcore: registered new interface driver cdc_ncm

[   13.735233] PPP generic driver version 2.4.2

[   13.740320] NET: Registered PF_PPPOX protocol family

[   13.746118] usbcore: registered new interface driver rndis_host

[   13.756247] b43-phy0: Broadcom 4352 WLAN found (core revision 42)

[   13.762677] b43-phy0 ERROR: FOUND UNSUPPORTED PHY (Analog 12, Type 11 (AC), Revision 1)

[   13.770590] b43 bcma0:1: probe with driver b43 failed with error -95

[   13.776932] b43-phy1: Broadcom 43217 WLAN found (core revision 30)

[   13.783393] b43-phy1: Found PHY: Analog 9, Type 4 (N), Revision 17

[   13.789469] b43-phy1: Found Radio: Manuf 0x17F, ID 0x2057, Revision 14, Version 1

[   13.797390] Broadcom 43xx driver loaded [ Features: PNL ]

[   13.803301] ieee80211 phy1: Selected rate control algorithm 'minstrel_ht'

[   13.813877] kmodloader: done loading kernel modules from /etc/modules.d/*

[   16.415375] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 PROBE feed-obj@0116c9b8: id=16 valid=1 entries=512 esz=8 maxf=2048 type=2 mem=01175b80 base=01175a18 ri=57 wi=56

[   16.431201] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 PROBE cpuring-obj@0116c0b8: entries=1024 esz=16 type=0 mem=0127e4c0 base=0127e368 ri=57 wi=57

[   16.445381] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-512: be16 0000 0000 0000  le32 00000000

[   16.455625] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-496: be16 0000 0000 0000  le32 00000000

[   16.465941] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-480: be16 0000 0000 0000  le32 00000000

[   16.476210] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-464: be16 0000 0000 0000  le32 00000000

[   16.486495] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-448: be16 0000 0000 0000  le32 00000000

[   16.496805] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-432: be16 0000 0000 0000  le32 00000000

[   16.507092] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-416: be16 0000 0000 0000  le32 00000000

[   16.517355] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-400: be16 0000 0000 0000  le32 00000000

[   16.527643] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-384: be16 23a1 0000 0000  le32 faafa123

[   16.537921] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-368: be16 0001 0100 0000  le32 00000100

[   16.548210] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-352: be16 40e3 0000 0000  le32 0127e340

[   16.558469] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-336: be16 0000 0000 0000  le32 00000000

[   16.568756] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-320: be16 0000 0000 0000  le32 00000000

[   16.579032] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-304: be16 0000 0000 0000  le32 00000000

[   16.589314] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-288: be16 0000 0000 0000  le32 00000000

[   16.599587] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-272: be16 0000 0000 0000  le32 00000000

[   16.609881] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-256: be16 0000 0000 0000  le32 00000000

[   16.620146] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-240: be16 0000 0000 0000  le32 00000000

[   16.630434] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-224: be16 0000 0000 0000  le32 00000000

[   16.640710] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-208: be16 0000 0000 0000  le32 00000000

[   16.650997] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-192: be16 0000 0000 0000  le32 00000000

[   16.661277] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-176: be16 0000 0000 0000  le32 00000000

[   16.671569] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-160: be16 0000 0000 0000  le32 00000000

[   16.681845] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-144: be16 0000 0000 0000  le32 00000000

[   16.692128] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-128: be16 0000 0000 0000  le32 00000000

[   16.702404] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-112: be16 0000 0000 0000  le32 00000000

[   16.712685] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-096: be16 0000 0000 0000  le32 00000000

[   16.722967] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-080: be16 d824 0000 0100  le32 012824d8

[   16.733260] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-064: be16 90e4 0000 0000  le32 0127e490

[   16.743534] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-048: be16 0000 0000 0000  le32 00000000

[   16.753818] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-032: be16 0000 0000 0000  le32 00000000

[   16.764096] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN mem-016: be16 0000 0000 0000  le32 00000000

[   16.774375] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.15 SCAN done entries=1024 candidates=0 (hints only)

[   16.784656] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 PROBE feed-hdr@01175a18: w00=011c w02=b600 w06=0100 w08=011ec600 w0c=0000 w0f=00

[   16.797725] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO hdr @82c00800: 01000010 00000100 01010110 00000100

[   16.808764] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot00 VALID w0=10000001 w1=00010000 w2=10010101 w3=00010000 plen=0

[   16.821292] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot01 VALID w0=10020201 w1=00010000 w2=10030301 w3=00010000 plen=0

[   16.833819] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot02 VALID w0=10040401 w1=00010000 w2=10050501 w3=00010000 plen=0

[   16.846348] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot03 empty (raw 00000000 00000000 00000000 00000000)

[   16.857763] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot04 empty (raw 00000000 00000000 00000000 00000000)

[   16.869149] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot05 empty (raw 00000000 00000000 00000000 00000000)

[   16.880562] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot06 empty (raw 00000000 00000000 00000000 00000000)

[   16.891969] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO slot07 empty (raw 00000000 00000000 00000000 00000000)

[   16.903399] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.16 PDFIFO done: slots_with_data=3/64 -> Runner IS delivering here; driver should follow PD FIFO

[   16.917468] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 got   : 81ffc000 000fc000 00000000 810fc000 00000000 00400000 00000000 00004000

[   16.931630] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST@82c10000 expect: 16008006 000000fc 000000fc 24008006 000000fc 000000fc 06f80b0a 00c03bad

[   16.945792] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v1.0.18 INST verdict: swap_match=0/8 raw_match=0/8 -> firmware NOT ours -- CFE loaded something else

[   17.123183] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP eth0 opened (v1.0.18, BE descriptors, SBPM TX, xrdp_debug=0)

[   17.133854] bcm6856-xrdp-eth 82c00000.ethernet eth0: XRDP v0.18.1 slot 122 truly empty (w1=00000000 w2=00000000 plen=0) -- retired preserving rest

[   17.155852] br-lan: port 1(eth0) entered blocking state

[   17.162879] br-lan: port 1(eth0) entered disabled state

[   17.169945] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered allmulticast mode

[   17.179078] bcm6856-xrdp-eth 82c00000.ethernet eth0: entered promiscuous mode

[   17.192970] br-lan: port 1(eth0) entered blocking state

[   17.198116] br-lan: port 1(eth0) entered forwarding state

[   17.977900] b43-phy1: Loading firmware version 784.2 (2012-08-15 21:35:19)

[   18.319564] br-lan: port 2(phy1-ap0) entered blocking state

[   18.325035] br-lan: port 2(phy1-ap0) entered disabled state

[   18.330671] b43 bcma1:1 phy1-ap0: entered allmulticast mode

[   18.336337] b43 bcma1:1 phy1-ap0: entered promiscuous mode

[   18.341865] br-lan: port 2(phy1-ap0) entered blocking state

[   18.347330] br-lan: port 2(phy1-ap0) entered forwarding state

[   18.356882] br-lan: port 2(phy1-ap0) entered disabled state

