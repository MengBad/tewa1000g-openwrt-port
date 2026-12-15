# BCM6856 冷启 ETH：R6 分配对照，尚未通包

CT210 /root/r6.ScWEx2Yi make -j4，strip 后 SHA256 b583b37f0a67272e4a67f3b97decc8d60bc461a625bbe8c3c80b249114bd3a4a，三端一致。COM3 严格推送，tmpfs；mode=0 原生读数 logs/p2_eth_r6_native.log，mode=1 首测 logs/p2_eth_r6_a.log。未重启，所称原生是本轮写入前而非上电瞬间。

## 更正旧判读

uboot/net_port/drivers/net/bcmbca/xrdp/rdp_drv_sbpm.c:34–36,64–72,152–157：请求 SA<<14，回复 ready31、valid0、BN=(reply&0x7ffe)>>1。0x80008001 是合法 BN 0，不是 0x4000；0x80070000 无效，不能拿来索引 PSRAM。按同一编码 0x8007c002 的 SA 是31而不是30，不能以此证明 SA30 已归还。poc/xrdp_cb_probe.c:124–136 在字节请求前先重建空闲链；data_path_6856.c:777 也写 01ffc000。旧试验不是单变量。

## 首测 A

```
INIT_FREE=817fc000 GL_TRSH=000a07ff ALLOC_RPLY=80070000 GRPKT p0=0 p1=0
XRDP_R6 enabled GLOBAL=01015e01 PC_STS=00001730->00001255 transitions=20 wake=00000000
XRDP_R6 before alloc egr=0/0
XRDP_R6 SA30 alloc=80070000 rejected; byte request
XRDP_R6 alloc=80070000 bn=0
XRDP_R6 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
XRDP_R6 mode1 DONE rc=-16
```

DATA 4096、INST 8192、CTX 384 各零差异。未写 QM_RST，仍能启核。两次请求都未观察到有效回复；字节写是否被接受未知。无证据判定是池空、阈值拒绝还是旧回复。未写 PSRAM/PD、未敲门铃，wake=0 是基线，不是消费证据。GTPKT、GRPKT 两端基线均 0，不能报发包后零增量。未达 RX 和 Linux 原型门槛。

## 止损点

INIT_FREE[27:14] 实读 0x5ff，旧试验重建后为 0x7ff；当前无完整 BN 所有权快照，不能把共享池重建纳入 core-only 100% 回滚。未重建。eth0 恢复 UP,LOWER_UP；模块卸载、临时文件清理。gpon-watch 前后 v0.4.7-phase1.14-cb6、010b、4800、LOCKED、0.000 mA。无 Flash 写入或重启。

## 专项批准后更新：一次重建，两轮发包，M1 未通过

以上止损点仅描述 A。后续获准在 eth0 down 下重建一次共享池并接受该池不能完整回滚。CT210 B /root/r6.bVLOvnBi SHA256 029f0c923540e888065c64b16b743449f2f912f4239fd1924e50ca621d3a89cc；C /root/r6.FP07Yh2w SHA256 5f7fa16c079802576f62e496d11e1a024ffd62553711896a542d0e8e7e6df9b0。最终 poc/xrdp_r6.c 为 C，已移除重建开关。均 make -j4、三端校验。

B 只改变池初始化：按表 777 写一次，3 次轮询后完成。无需字节请求，SA30 即得 BN0。C 沿用已重建池，取得 BN2047，按主线补丁 809 和 U-Boot tx_bb_id(0)=32 仅临时置有线 p0 TX_EN。两次 60 B ARP probe，源 IP 0.0.0.0，PSRAM 逐字节回读。两次均未观测到门铃归零、出口或 MAC 计数增量。长度事后为零，未在发布时捕获非零读数，不能单独判定消费。门铃寄存器也可能保留线程号，不能单靠它断言未调度。C 起始 wake=1，不能视为相同起点。未二次释放已发布 BN，归属待核；不能声称整机状态恢复。

### 启动表边界

data_path_6856.c 211–212 同基址，605/1134 的 0102bb01 相对 01015e01 异或 0003e500，未证实非使能位，不盲写。613–617 82d08、618–723 82d94/95、724–776 82d90、778–894 82d99/9a、895–1130 82d80/82/83、1131–1133 82100000 与 82d96/97 均有 R6 未回放的配置。页分组不等于寄存器语义；未做全页硬件读写或验证 BBH/QM 初始化。跳过禁区和跨域复位。1135–1140 的六个字节在 R6 提前写入。后续优先核实 +5c 字段是否实际 PC、+4 的读回语义，核对 BBH TX LAN 目标队列与 DMA 使能、出口计数映射，先追 PD 发布和长度清零时刻，不再重复建池。未触发 RX、主线补丁门槛。

### p2_eth_r6_b.log
```text
XRDP_R6 === mode=1 global_val=01015e01 cur_GLOBAL=01015e00 off44=00000000 off4c=00000000 QM_RST=deadbeaf GTPKT p0=0 p1=0 ===
[15650.683112] XRDP_R6 before GLOBAL=01015e00 PC_STS=00001482->00001482 transitions=0 wake=00000000
[15650.693564] XRDP_R6 CTX HOLE[384..511] before_all_ff=1
[15650.698588] XRDP_R6 INIT_FREE=817fc000 GL_TRSH=000a07ff ALLOC_RPLY=80070000 GRPKT p0=0 p1=0
[15650.708402] XRDP_R6 CTX HOLE[384..511] after_all_ff=1 (read only)
[15650.714951] XRDP_R6 VERIFY region=DATA words=4096 real_diffs=0 tolerated=0 OK
[15650.723116] XRDP_R6 VERIFY region=INST words=8192 real_diffs=0 tolerated=0 OK
[15650.730183] XRDP_R6 VERIFY region=CTX words=384 real_diffs=0 tolerated=0 OK
[15650.737035] XRDP_R6 VERIFY-CTX depth=384 (hole 384..511 skipped in mode=1)
[15650.743870] XRDP_R6 shared INIT_FREE after=81ffc000 polls=3 (not rolled back)
[15650.751055] XRDP_R6 enabled GLOBAL=01015e01 PC_STS=000017fa->000012fd transitions=20 wake=00000000
[15650.759884] XRDP_R6 before alloc egr=0/0
[15650.763768] XRDP_R6 alloc=80008001 bn=0
[15650.777942] XRDP_R6 ARP=60 PSRAM=82600000 wake=00000000->00000001 consumed=0 zero_samples=0 GTPKT p0=0->0 delta=0 p1=0->0 delta=0
[15650.789555] XRDP_R6 kicked GLOBAL=01015e01 PC_STS=00001850->00001345 transitions=20 wake=00000001
[15650.798293] XRDP_R6 length=0 egr=0/0 GRPKT p0=0 p1=0
[15650.806103] XRDP_R6 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[15650.814240] XRDP_R6 mode1 DONE rc=-61
if test -d /sys/module/xrdp_r6; then rmmod xrdp_r6; fi; ip link set eth0 up; ip link show eth0
[15651.095417] bcm6856-xrdp-eth 82140000.ethernet eth0: XRDP eth0 opened (v1.0.9-cb5, BE descriptors, SBPM TX, xrdp_debug=0)
[15651.108138] br-lan: port 1(eth0) entered blocking state
[15651.113270] br-lan: port 1(eth0) entered forwarding state
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff
rm -f /tmp/r6.gz /tmp/r6 /tmp/r6.ko; test ! -e /tmp/r6.ko && test ! -d /sys/module/xrdp_r6

gpon-watch | grep -E "v0.4|overall|TX_Bias|PLL_LOCK|CAL_STATUS"
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)

```

### p2_eth_r6_c.log
```text
XRDP_R6 === mode=1 global_val=01015e01 cur_GLOBAL=01015e00 off44=00000000 off4c=00000000 QM_RST=deadbeaf GTPKT p0=0 p1=0 ===
[15738.136614] XRDP_R6 before GLOBAL=01015e00 PC_STS=00000570->00000570 transitions=0 wake=00000001
[15738.147087] XRDP_R6 CTX HOLE[384..511] before_all_ff=1
[15738.152117] XRDP_R6 INIT_FREE=81ffc000 GL_TRSH=000a07ff ALLOC_RPLY=80008001 GRPKT p0=0 p1=0
[15738.161921] XRDP_R6 CTX HOLE[384..511] after_all_ff=1 (read only)
[15738.168465] XRDP_R6 VERIFY region=DATA words=4096 real_diffs=0 tolerated=0 OK
[15738.176629] XRDP_R6 VERIFY region=INST words=8192 real_diffs=0 tolerated=0 OK
[15738.183703] XRDP_R6 VERIFY region=CTX words=384 real_diffs=0 tolerated=0 OK
[15738.190558] XRDP_R6 VERIFY-CTX depth=384 (hole 384..511 skipped in mode=1)
[15738.197393] XRDP_R6 p0 CMD=010000d8 MODE=0000001a FRMLEN=000005ee
[15738.203533] XRDP_R6 p0 TX CMD=010000d9
[15738.207281] XRDP_R6 enabled GLOBAL=01015e01 PC_STS=000008f4->000003e3 transitions=20 wake=00000001
[15738.216119] XRDP_R6 before alloc egr=0/0
[15738.220004] XRDP_R6 alloc=80008fff bn=2047
[15738.234435] XRDP_R6 ARP=60 PSRAM=8263ff80 wake=00000001->00000001 consumed=0 zero_samples=0 GTPKT p0=0->0 delta=0 p1=0->0 delta=0
[15738.246052] XRDP_R6 kicked GLOBAL=01015e01 PC_STS=00001c8c->0000178f transitions=20 wake=00000001
[15738.254798] XRDP_R6 length=0 egr=0/0 GRPKT p0=0 p1=0
[15738.259721] XRDP_R6 restored p0 CMD=010000d8
[15738.266866] XRDP_R6 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[15738.275013] XRDP_R6 mode1 DONE rc=-61
if test -d /sys/module/xrdp_r6; then rmmod xrdp_r6; fi; ip link set eth0 up; ip link show eth0
[15738.544501] bcm6856-xrdp-eth 82140000.ethernet eth0: XRDP eth0 opened (v1.0.9-cb5, BE descriptors, SBPM TX, xrdp_debug=0)
[15738.557254] br-lan: port 1(eth0) entered blocking state
[15738.562385] br-lan: port 1(eth0) entered forwarding state
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff
rm -f /tmp/r6.gz /tmp/r6 /tmp/r6.ko; test ! -e /tmp/r6.ko && test ! -d /sys/module/xrdp_r6

gpon-watch | grep -E "v0.4|overall|TX_Bias|PLL_LOCK|CAL_STATUS"
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)

```

### 延后复核
```text
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff

```

## R7：BBH_TX unified[0] 已计一帧，MAC MIB 未计数（2/2 止损）

本地 bcm6856_ag 的 XRDP_AG.h 是 404 JSON。替代证据：_patch/pon_p2/rdpa.ko 的 ELF *_ADDRS 和 *_REG 记录（vmwork/ru7.py，未加载原厂模块），按 RU 偏移、阵列上限和步长匹配 data_path_6856.c:613–1133。映射见 logs/r7_ru.csv，compare=1 是候选直接读取，不是写授权；未展开 MEMSET/自增记录。360 个去重配置地址，首轮 341 项不同，含无效读数，不等于缺失项数。

- 82d08400 RNR_QUAD0，+100 DMA_ARB_CFG；82d80000 DSPTCHR；82100000 QM。82d96000/97000 是 UBUS_MSTR，未回放。82d94000 起为 BBH_RX，步长400。82d99000 SBPM 未重建；82d99800/99c00/9a000/9a400 分别 DMA0..3；82d9a800 PSRAM 控制。82d90000 BBH_TX0，旧 LAN +400 等读 deadbeef，未写。UNIMAC_MIB_ADDRS 82da8180 加有符号偏移 -d8/-98/-158 得 GTPKT a8、GTBYT e8、GRPKT 28（相对 82da8000），p1 应加400。p0/p1 BB ID 32/96，仅验证逻辑口0，未证实外壳插口。
- ag_drv_rnr_regs_rnr_freq_set 在 GLOBAL 读改写中保留 ff0000ff 并 OR 入低16位左移8，get 取 +1 半字。XOR 3e500 实为7位 8,10,13,14,15,16,17；[23:8] 350 vs 699，不据此推断时钟实频，保持现场值。
- A logs/p2_eth_r7_a.log CT210 /root/r7.IluSEehe make -j4 SHA256 aeb7e93d74e14a3b39efa8d82aac63a9e02e2a84408a0068e58b53f5dcc00bdf。附加 reply!=prev 条件未满足，80008fff，rc=-16，未提交。不能证明分配失败或无未归还 BN。SRAMPD=2 SRAMPKT=2 SRAMBYTE=0；配置 BBCFG=0，DMA0/2 ch0 READS 和 SOURCE 为零。计数可能读清，不跨轮相减。
- B logs/p2_eth_r7_b.log CT210 /root/r7.oM6Ths15 make -j4 SHA256 ae9d690da4351291e7df6e01b6f0ea8ee894b53b9649a7796aaa5786610c830c。恢复原厂 ready/valid 判据，同值不能独立证明新分配。BBH_TX0 偏移 0,4,20,24,c,18,908,920,940,960,980,800,850,3c；DMA0/2 通道0 偏移24,44,64,84，SOURCE 201f 对应高字节 20。合计22项读回通过。未改全局调度、UBUS 或复位。PSRAM 写 60B，门铃前后 PD +4 读回 8000403c→0。82d90a00/30/38/50 和 82d9a170 均有硬件活动；egr 2→3。consumed 只是门铃自清零指标，不能否认 PD 消费。断点在 unified[0] 计数至 MAC MIB 之间，不能断言具体 FIFO、时钟或物理端口。已发布 BN 未重复 free，自动回收未证实。无 RX/主线原型门禁。后续优先核对 MAC 接口选择、端口映射与 MIB 使能，不扩大写集。

```text
XRDP_R7 LAN cfg verified=22
[16207.245001] XRDP_R7 enabled GLOBAL=01015e01 PC_STS=00001c79->00001782 transitions=20 wake=00000001
[16207.253835] XRDP_R7 before alloc egr=2/0
[16207.257719] XRDP_R7 pre SRAMPD=0 DDRPD=0 PDDROP=0 LENERR=0 SRAMPKT=0 SRAMBYTE=0 unified=0/0 GTBYT=0/0
[16207.266883] XRDP_R7 pre DMA0 tx_acc=0/0 pending=0/0 nempty=0
[16207.272499] XRDP_R7 pre DMA1 tx_acc=0/0 pending=0/0 nempty=0
[16207.278108] XRDP_R7 pre DMA2 tx_acc=0/0 pending=0/0 nempty=0
[16207.283732] XRDP_R7 pre DMA3 tx_acc=0/0 pending=0/0 nempty=0
[16207.289345] XRDP_R7 prev=80008fff
[16207.292623] XRDP_R7 alloc=80008fff bn=2047
[16207.296695] XRDP_R7 PD pre=8000403c post=00000000 length=60->0 BB=00000020
[16207.313876] XRDP_R7 ARP=60 PSRAM=8263ff80 wake=00000001->00000001 consumed=0 zero_samples=0 GTPKT p0=0->0 delta=0 p1=0->0 delta=0
[16207.325494] XRDP_R7 kicked GLOBAL=01015e01 PC_STS=000000cd->00001be8 transitions=20 wake=00000001
[16207.334242] XRDP_R7 post SRAMPD=1 DDRPD=0 PDDROP=0 LENERR=0 SRAMPKT=1 SRAMBYTE=60 unified=1/0 GTBYT=0/0
[16207.343571] XRDP_R7 post DMA0 tx_acc=0/0 pending=0/0 nempty=0
[16207.349273] XRDP_R7 post DMA1 tx_acc=0/0 pending=0/0 nempty=0
[16207.354970] XRDP_R7 post DMA2 tx_acc=1/0 pending=0/0 nempty=0
[16207.360677] XRDP_R7 post DMA3 tx_acc=0/0 pending=0/0 nempty=0
[16207.366375] XRDP_R7 length=0 egr=3/0 GRPKT p0=0 p1=0
[16207.371410] XRDP_R7 LAN restore bad=0
[16207.374963] XRDP_R7 restored p0 CMD=010000d8
[16207.382114] XRDP_R7 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[16207.390260] XRDP_R7 mode1 DONE rc=-61
if test -d /sys/module/xrdp_r7; then rmmod xrdp_r7; fi; ip link set eth0 up; ip link show eth0
[16207.665744] bcm6856-xrdp-eth 82140000.ethernet eth0: XRDP eth0 opened (v1.0.9-cb5, BE descriptors, SBPM TX, xrdp_debug=0)
[16207.678482] br-lan: port 1(eth0) entered blocking state
[16207.683608] br-lan: port 1(eth0) entered forwarding state
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff
rm -f /tmp/r7.gz /tmp/r7 /tmp/r7.ko; test ! -e /tmp/r7.ko && test ! -d /sys/module/xrdp_r7

gpon-watch | grep -E "v0.4|overall|TX_Bias|PLL_LOCK|CAL_STATUS"
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)

延后复核
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
```

## R8：p0 TX+RX，本地环回开/关，发包 2/2，MIB 门槛未过

CT210 /root/r8.bW5Jv6oi make -j4，SHA256 46a0eeeb5c97df6735e41850dc7ed5bb23078bbcd1c990e34382fd65ff240f80。poc/xrdp_r8.c，logs/p2_eth_r8_native.log 只读基线。原厂 ELF UNIMAC_RDP_ADDRS 步长1000，MISC 82daa000 与 MIB 82da8180 步长400。按 https://raw.githubusercontent.com/torvalds/linux/master/drivers/net/ethernet/broadcom/unimac.h 解码：CMD 010000d8 为 1G 档、PROMISC、CRC_FWD、PAUSE_FWD、NO_LEN_CHK；bit22 AUTO_CONFIG、bit13 RESET、TX/RX 均0。MODE 1a 低2位2，bit5 link=0。六口均无 MAC link 指示，MDIO sysfs 无设备，eth0 无 phydev，不足以判断四个 EGPHY 是否插线。p0 STAT 1048 其余48，不能凭此推断物理映射。FLUSH、MISC RST、MIB_CTRL 均零，EEE=40；没有时钟、路由或计数使能的独立证据。未改 MISC/复位/INIT_FREE。

A loop=1、B loop=0，其余同为 lan=0 mac_test=1。两次均出现 PD 60→0 和 SRAMPKT=1 SRAMBYTE=60，但 R7 的 unified[0]=1 本次未复现。注意 R8 在读取 BBH 计数前逐口打印，采样窗口不同；不能单独归因于 RX_EN。六口均未通过 GTPKT/GTBYT；未触发 RX 与主线原型。优先核查 unified 出队握手、MISC STAT 位义与独立 PHY BMSR，先确认计数采样语义。

### a
```text
XRDP_R8 PD pre=8000403c post=00000000 length=60->0 BB=00000020
[16508.565194] XRDP_R8 post p0 CMD=010080db MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=1048 RST=0 MIB_CTRL=0
[16508.576187] XRDP_R8 post p0 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16508.587072] XRDP_R8 post p1 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16508.597959] XRDP_R8 post p1 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16508.608845] XRDP_R8 post p2 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16508.619731] XRDP_R8 post p2 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16508.630619] XRDP_R8 post p3 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16508.641504] XRDP_R8 post p3 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16508.652390] XRDP_R8 post p4 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16508.663277] XRDP_R8 post p4 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16508.674162] XRDP_R8 post p5 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16508.685049] XRDP_R8 post p5 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16508.695941] XRDP_R8 ARP=60 PSRAM=82600000 wake=00000001->00000001 consumed=0 zero_samples=0 GTPKT p0=0->0 delta=0 p1=0->0 delta=0
[16508.707619] XRDP_R8 kicked GLOBAL=01015e01 PC_STS=00001681->00001184 transitions=20 wake=00000001
[16508.716382] XRDP_R8 post SRAMPD=1 DDRPD=0 PDDROP=0 LENERR=0 SRAMPKT=1 SRAMBYTE=60 unified=0/0 GTBYT=0/0
[16508.725701] XRDP_R8 post DMA0 tx_acc=0/0 pending=0/0 nempty=0
[16508.731394] XRDP_R8 post DMA1 tx_acc=0/0 pending=0/0 nempty=0
[16508.737091] XRDP_R8 post DMA2 tx_acc=2/0 pending=0/0 nempty=0
[16508.742798] XRDP_R8 post DMA3 tx_acc=0/0 pending=0/0 nempty=0
[16508.748496] XRDP_R8 length=0 egr=4/0 GRPKT p0=0 p1=0
[16508.753534] XRDP_R8 LAN restore bad=0
[16508.757084] XRDP_R8 restored selected CMD=010000d8
[16508.764743] XRDP_R8 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[16508.772886] XRDP_R8 mode1 DONE rc=-61
if test -d /sys/module/xrdp_r8; then rmmod xrdp_r8; fi; ip link show eth0 | grep -q ,UP, || ip link set eth0 up; ip link show eth0
[16509.370353] bcm6856-xrdp-eth 82140000.ethernet eth0: XRDP eth0 opened (v1.0.9-cb5, BE descriptors, SBPM TX, xrdp_debug=0)
[16509.383063] br-lan: port 1(eth0) entered blocking state
[16509.388184] br-lan: port 1(eth0) entered forwarding state
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff
rm -f /tmp/r8.gz /tmp/r8 /tmp/r8.ko; test ! -e /tmp/r8.ko && test ! -d /sys/module/xrdp_r8

gpon-watch | grep -E "v0.4|overall|TX_Bias|PLL_LOCK|CAL_STATUS"
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)

```

### b
```text
XRDP_R8 PD pre=8000403c post=00000000 length=60->0 BB=00000020
[16530.974789] XRDP_R8 post p0 CMD=010000db MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=1048 RST=0 MIB_CTRL=0
[16530.985790] XRDP_R8 post p0 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16530.996675] XRDP_R8 post p1 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16531.007562] XRDP_R8 post p1 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16531.018447] XRDP_R8 post p2 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16531.029334] XRDP_R8 post p2 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16531.040222] XRDP_R8 post p3 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16531.051107] XRDP_R8 post p3 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16531.061993] XRDP_R8 post p4 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16531.072880] XRDP_R8 post p4 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16531.083765] XRDP_R8 post p5 CMD=010000d8 MODE=0000001a FLUSH=0 FIFO=0 EEE=40 CFG=1 EXT=e00600/20 STAT=48 RST=0 MIB_CTRL=0
[16531.094659] XRDP_R8 post p5 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16531.105691] XRDP_R8 ARP=60 PSRAM=8263ff80 wake=00000001->00000001 consumed=0 zero_samples=0 GTPKT p0=0->0 delta=0 p1=0->0 delta=0
[16531.117309] XRDP_R8 kicked GLOBAL=01015e01 PC_STS=000002a1->00001db4 transitions=20 wake=00000001
[16531.126083] XRDP_R8 post SRAMPD=1 DDRPD=0 PDDROP=0 LENERR=0 SRAMPKT=1 SRAMBYTE=60 unified=0/0 GTBYT=0/0
[16531.135392] XRDP_R8 post DMA0 tx_acc=0/0 pending=0/0 nempty=0
[16531.141091] XRDP_R8 post DMA1 tx_acc=0/0 pending=0/0 nempty=0
[16531.146788] XRDP_R8 post DMA2 tx_acc=3/0 pending=0/0 nempty=0
[16531.152496] XRDP_R8 post DMA3 tx_acc=0/0 pending=0/0 nempty=0
[16531.158193] XRDP_R8 length=0 egr=5/0 GRPKT p0=0 p1=0
[16531.163232] XRDP_R8 LAN restore bad=0
[16531.166781] XRDP_R8 restored selected CMD=010000d8
[16531.174445] XRDP_R8 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[16531.182594] XRDP_R8 mode1 DONE rc=-61
if test -d /sys/module/xrdp_r8; then rmmod xrdp_r8; fi; ip link show eth0 | grep -q ,UP, || ip link set eth0 up; ip link show eth0
[16531.792163] bcm6856-xrdp-eth 82140000.ethernet eth0: XRDP eth0 opened (v1.0.9-cb5, BE descriptors, SBPM TX, xrdp_debug=0)
[16531.804901] br-lan: port 1(eth0) entered blocking state
[16531.810031] br-lan: port 1(eth0) entered forwarding state
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff
rm -f /tmp/r8.gz /tmp/r8 /tmp/r8.ko; test ! -e /tmp/r8.ko && test ! -d /sys/module/xrdp_r8

gpon-watch | grep -E "v0.4|overall|TX_Bias|PLL_LOCK|CAL_STATUS"
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)

```

## R9：QEGPHY 四路处于掉电配置，未通过 MAC 门禁（2/2）

CT210 /root/r9.Guv4PczF make -j4，poc/xrdp_r9.c，双端 SHA256 db12a800c6ab31602bcf4fab8806f863c6cbc9df2024200faaa8d2bf48645853。A TX-only，B TX+RX，无环回；维持原22项配置写集。时间从门铃写前到各组读取开始，非硬件事件时间。延后打印。

- hardware/bcm6856_src/bcm963xx/6856_map_part.h:3506 + uboot/net_port/drivers/net/bcmbca/phy/phy_drv_6846_egphy.c:85,98–108,203–266：0x82db2208 **只读** 0010105f，IDDQ_BIAS=1、EXT_PWR_DOWN=0xf、IDDQ_GLOBAL_PWR=1、CK25_DIS=0、PHY_RESET=0、PHYAD=1、PLL_CLK125_250_SEL=0。四路关断，不能当作可用铜口。选125档不等于有时钟。禁止改此地址；未获 BMSR、TX 时钟波形或内部环回时钟依赖证据，不能断言唯一根因。
- rdpa.ko bcm_unimac_misc_cli_get +1b0 STAT getter，+224 mac_tx_empty，+29c mac_stats_update，结合 getter UBFX：1048 vs 48 差 bit12 统计更新，不是 link；bit6 均空，speed[3:2]=2，pause=0。CFG=1 direct_gmii=1、gport_mode=0；EXT1=e00600 max_pkt_size=1536、拥塞阈值224；EXT2=20 pause阈值32，内外背压位0；统计更新 mask=0。mac_drv_unimac.c:21–53 按板旗选直连及开双使能，不证明时钟到位。
- runner_drv/rdp_drv_bbh_tx.c:845–852 和 ELF +a50/+a70 stride4 是每口包/字节统计，非占用/峰值接口。A pre Ubyte=60 是发包前残留，非本帧。两臂 Unified 首读及复读均零，不能证明包寄存器 RC；SRAM 对则呈读清。R8 ports() 未访问 Unified；同 CMD 的 A 也未复现 R7，排除仅 RX_EN 或六口打印延迟就能解释。不能据此判定丢弃位置。
- logs/r7_ru.csv:113–157，data_path_6856.c:724–763，BB=32 lane0、MACTYPE=1，Unified PDBASE/SIZE 原值已匹配，LAN 别名及 PDEMPTY 读 deadbeef，不写。GTXTHRESH 原厂低位0..3连续配置，探针只写最后值；EEE 原值0。无分项备份恢复证明，不扩写。尚未证实 Unified 出口握手。六口 GTPKT/GTBYT/GRPKT 均0，停止，不推进 RX/0006。
- A/B LAN 与核心 bad=0、CMD 恢复、eth0 UP、临时模块清理、COM3 关闭。恢复不包含硬件计数及已发布 BN。未写禁区、INIT_FREE 或 Flash。approvals_allowed：本轮未见额外审批事件。

### logs/p2_eth_r9_a.log
```text
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
[16926.005481] XRDP_R9 QCTRL=0010105f mask=0 LAN=deadbeef/deadbeef UNI=80000/70007 GTX=10001 EEE=0 PDEMPTY=deadbeef
[16926.059211] XRDP_R9 selected TX CMD=010000d9
[16926.100384] XRDP_R9 pre DMA2 tx_acc=3/0 pending=0/0 nempty=0
[16926.118970] XRDP_R9 pre Ubyte=60 STAT=1048
[16926.125136] XRDP_R9 ns=380 U=0/0 repeat=0/0 STAT=1048 DMA2=4 SRAM=1/60 GT=0/0 len=0
[16926.132676] XRDP_R9 ns=2080 U=0/0 repeat=0/0 STAT=1048 DMA2=4 SRAM=0/0 GT=0/0 len=0
[16926.140275] XRDP_R9 ns=13780 U=0/0 repeat=0/0 STAT=1048 DMA2=4 SRAM=0/0 GT=0/0 len=0
[16926.147958] XRDP_R9 ns=115520 U=0/0 repeat=0/0 STAT=1048 DMA2=4 SRAM=0/0 GT=0/0 len=0
[16926.155739] XRDP_R9 ns=1117260 U=0/0 repeat=0/0 STAT=1048 DMA2=4 SRAM=0/0 GT=0/0 len=0
[16926.163601] XRDP_R9 ns=2119000 U=0/0 repeat=0/0 STAT=1048 DMA2=4 SRAM=0/0 GT=0/0 len=0
[16926.171464] XRDP_R9 PD pre=8000403c post=00000000 length=60->0 BB=00000020
[16926.199661] XRDP_R9 post p0 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16926.376955] XRDP_R9 LAN restore bad=0
[16926.388139] XRDP_R9 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[16926.396298] XRDP_R9 mode1 DONE rc=-61
```

### logs/p2_eth_r9_b.log
```text
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
[16947.616156] XRDP_R9 QCTRL=0010105f mask=0 LAN=deadbeef/deadbeef UNI=80000/70007 GTX=10001 EEE=0 PDEMPTY=deadbeef
[16947.669915] XRDP_R9 selected TX CMD=010000db
[16947.711088] XRDP_R9 pre DMA2 tx_acc=4/0 pending=0/0 nempty=0
[16947.729416] XRDP_R9 pre Ubyte=0 STAT=1048
[16947.735495] XRDP_R9 ns=440 U=0/0 repeat=0/0 STAT=1048 DMA2=5 SRAM=1/60 GT=0/0 len=0
[16947.743030] XRDP_R9 ns=2120 U=0/0 repeat=0/0 STAT=1048 DMA2=5 SRAM=0/0 GT=0/0 len=0
[16947.750635] XRDP_R9 ns=13840 U=0/0 repeat=0/0 STAT=1048 DMA2=5 SRAM=0/0 GT=0/0 len=0
[16947.758317] XRDP_R9 ns=115560 U=0/0 repeat=0/0 STAT=1048 DMA2=5 SRAM=0/0 GT=0/0 len=0
[16947.766099] XRDP_R9 ns=1117300 U=0/0 repeat=0/0 STAT=1048 DMA2=5 SRAM=0/0 GT=0/0 len=0
[16947.773960] XRDP_R9 ns=2119040 U=0/0 repeat=0/0 STAT=1048 DMA2=5 SRAM=0/0 GT=0/0 len=0
[16947.781825] XRDP_R9 PD pre=8000403c post=00000000 length=60->0 BB=00000020
[16947.810009] XRDP_R9 post p0 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[16947.987263] XRDP_R9 LAN restore bad=0
[16947.998453] XRDP_R9 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[16948.006597] XRDP_R9 mode1 DONE rc=-61
[16926.388139] XRDP_R9 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[16926.396298] XRDP_R9 mode1 DONE rc=-61
```

## R10：QEGPHY 上电后 p0 MAC TX 与环回 RX 通过；未证明外线或 CPU RX

CT210 make -j4，A /root/r10.fYExiwtA SHA256 8531fe734c9c4cd5c04a638182f6d7ee56e5d65a500bea7191647805e81993c0，B /root/r10.JwdyZpO2 acfb37563f424b8b70fcb98f7b7071e52580f32ed00c351077b077fcc857c5f9。poc/xrdp_r10.c 最终版以发包前计数判定，B 不清零。A 原生0/0→上电1/64→本帧2/128，GR 0→1；上电时已有历史活动，不能算两次新发。B 非环回2/128→3/192，GR仍1。两臂 Unified 首读1/60、复读0/0，表现为读清；DMA2 5→6→7。相同22项下无需额外 GTXTHRESH 写入即可通过 p0 单帧；不外推多队列。支持上电解除阻塞，未测具体时钟线。

phy/Makefile:43–56、phy_drv_6846_egphy.c:85,98–108,207–266：只改 82db2208，0010105f→10115f→30115f→30111e→301100→101100→101000，每步1ms，倒数第二步直接释放复位，再等3s。无 AFE 写。6856_map_part.h:105,109,143,179,1348 与 mdio_drv_impl5.c:94–112、mdio_drv_common.c:57–80：ff85a068 已选内部，ff802064 已 C22，ff802060 仅发读命令，未改选择/配置。双读 1/3/4=79c9 link=0，2=0000 未确认有效，不能定位插线。六口 MODE/STAT 见 native/awake/post。无持续上电时 GPON 采样，仅前后核验。

### logs/p2_eth_r10_a.log
```text
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
[17199.533996] XRDP_R10 native p0 GTPKT=0 GTBYT=0 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[17202.768687] XRDP_R10 powered QCTRL=00101000
[17202.772807] XRDP_R10 MDIO sel=0 cfg=91 cmd=0
[17202.777023] XRDP_R10 BMSR id=1 sample=0 raw=082179c9
[17202.781963] XRDP_R10 BMSR id=1 sample=1 raw=082179c9
[17202.786873] XRDP_R10 BMSR id=2 sample=0 raw=08410000
[17202.791805] XRDP_R10 BMSR id=2 sample=1 raw=08410000
[17202.796724] XRDP_R10 BMSR id=3 sample=0 raw=086179c9
[17202.801652] XRDP_R10 BMSR id=3 sample=1 raw=086179c9
[17202.806572] XRDP_R10 BMSR id=4 sample=0 raw=088179c9
[17202.811502] XRDP_R10 BMSR id=4 sample=1 raw=088179c9
[17202.827653] XRDP_R10 awake p0 GTPKT=1 GTBYT=64 GRPKT=0 GRBYT=0 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[17202.949492] XRDP_R10 selected TX CMD=010080db
[17202.970626] XRDP_R10 pre SRAMPD=0 DDRPD=0 PDDROP=0 LENERR=0 SRAMPKT=0 SRAMBYTE=0 unified=4/0 GTBYT=64/0
[17203.016633] XRDP_R10 ns=380 U=1/60 repeat=0/0 STAT=58 DMA2=6 SRAM=1/60 GT=2/128 len=0
[17203.091766] XRDP_R10 post p0 GTPKT=2 GTBYT=128 GRPKT=1 GRBYT=64 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[17203.271102] XRDP_R10 LAN restore bad=0
[17203.274741] XRDP_R10 restored selected CMD=010000d8
[17203.285585] XRDP_R10 Qrestore=0010105f bad=0
[17203.292627] XRDP_R10 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[17203.300860] XRDP_R10 mode1 DONE rc=0
```

### logs/p2_eth_r10_b.log
```text
BCM6856 GPON RX-only monitor        v0.4.7-phase1.14-cb6
   overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
     PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
     CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
[17247.119727] XRDP_R10 native p0 GTPKT=2 GTBYT=128 GRPKT=1 GRBYT=64 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[17250.378687] XRDP_R10 powered QCTRL=00101000
[17250.382801] XRDP_R10 MDIO sel=0 cfg=91 cmd=88179c9
[17250.387536] XRDP_R10 BMSR id=1 sample=0 raw=082179c9
[17250.392470] XRDP_R10 BMSR id=1 sample=1 raw=082179c9
[17250.397385] XRDP_R10 BMSR id=2 sample=0 raw=08410000
[17250.402315] XRDP_R10 BMSR id=2 sample=1 raw=08410000
[17250.407236] XRDP_R10 BMSR id=3 sample=0 raw=086179c9
[17250.412164] XRDP_R10 BMSR id=3 sample=1 raw=086179c9
[17250.417085] XRDP_R10 BMSR id=4 sample=0 raw=088179c9
[17250.422014] XRDP_R10 BMSR id=4 sample=1 raw=088179c9
[17250.437994] XRDP_R10 awake p0 GTPKT=2 GTBYT=128 GRPKT=1 GRBYT=64 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[17250.560005] XRDP_R10 selected TX CMD=010000db
[17250.581140] XRDP_R10 pre SRAMPD=0 DDRPD=0 PDDROP=0 LENERR=0 SRAMPKT=0 SRAMBYTE=0 unified=0/0 GTBYT=128/0
[17250.613366] XRDP_R10 baseline GT=2/128 GR=1/64
[17250.631300] XRDP_R10 ns=740 U=1/60 repeat=0/0 STAT=48 DMA2=7 SRAM=1/60 GT=3/192 len=0
[17250.706428] XRDP_R10 post p0 GTPKT=3 GTBYT=192 GRPKT=1 GRBYT=64 TFCS/OVR/FRG/JBR=0/0/0/0 RFCS/FLR/OVR/JBR/UND/FRG=0/0/0/0/0/0
[17250.885756] XRDP_R10 LAN restore bad=0
[17250.889395] XRDP_R10 restored selected CMD=010000d8
[17250.900232] XRDP_R10 Qrestore=0010105f bad=0
[17250.907274] XRDP_R10 core-only ROLLBACK 100% RESTORED bad=0 GLOBAL=01015e00 QM_RST=deadbeaf
[17250.915500] XRDP_R10 mode1 DONE rc=0
```

### M2 / M3：0006-bcm6856-xrdp-eth-coldboot-v108.patch 审定清单（未修改补丁）

1. 现状：0006:494,2465–2471,3087 仍依赖 0127e4c0 静态 CFE 环，3146 coherent 分配用于 TX。拒绝作为冷启 RX 回退。probe 申请独占 ETH 资源、DMA mask、NAPI、phylib；open 前停队列、断 carrier、确认核已停及共享资源所有权。严禁全域复位。
2. 铜口按上述时序和板级 port_map 启动，核实 PHY ID、BMSR、协商及 AFE 要求。SBPM 只在独占且真正未初始化的冷启执行一次 INIT_FREE，等待 ready 并验证阈值；已建池只验证，未知即停。R10 未重建。
3. 停核下加载匹配版本 Core0 INST 8192、DATA 4096、CTX 384 字并回读，跳过空洞，明确 PRED/其他核驻留依赖，不能把本次热测当全冷启。沿用探针 txoff 14项 + DMA0/2 各4项，逐项回读；GLOBAL+44=826、+4c=4（十六进制），完成 RX 资源发布后启核。按链路设置 MAC，正常双使能、禁环回。
4. RX 先对照 data_path_6856.c 的 BBH_RX0、SDMA、DSPTCHR 目的队列/任务和最后使能顺序，确认入口、丢弃、分发、Runner 逐级增量。rdd_data_structures.h:85–86 给出 Core0+800 的64项 SRAM FIFO；不能假定支持 DRAM 环。以带序号环回验证 PD 布局、所有权、端序、长度、源口、BN 链及 ACK；rdp_drv_sbpm.c:288–310 参考首段 headroom 与后续段，校验范围、链长、防环、只归还一次。
5. CPU 环用 dma_alloc_coherent 独立分配，若微码无 DMA 环 ABI 则先做 SRAM FIFO→软件环→NAPI，不向未知位置写 DMA 地址。直投须先证明基址高低位、深度、索引、回收协议。dma_rmb/wmb 配合所有权，越界拒收、补槽后发布，NAPI budget/回绕/断流恢复；用唯一载荷逐字节比对和 Linux rx_packets 证明上送。
6. TX 走 SA30、PSRAM 多 BN、Core0+50 大端 PD、+dc=32、长度最后发布、门铃1；用 PD 消费与计数差验收，不能重复释放。stop 先禁入口与队列、同步 NAPI/中断、排空 DMA 再释放环、逆序恢复。验收须另获冷启许可，做无 CFE 冷启、ARP/双向流量、跨环持续压测、MTU1500 完整13107200 B SHA256、rx_bad_phys=0、零 Oops、GPON 不退化。未执行刷写。

两臂已恢复配置和 eth0，清理临时文件并关闭 COM3；MIB、MDIO 读响应、硬件 BN 等动态状态不回写。approvals_allowed：未见额外审批事件。
