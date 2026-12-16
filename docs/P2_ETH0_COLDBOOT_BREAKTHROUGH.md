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

## R11 预检：CT210 SSH 超时，未编译、未加载（0/2）

2026-12-16：10.0.0.221:22 Connection timed out；Windows 默认路由 192.168.42.129，未改 IP。logs/p2_eth_r11_preflight.log 仅为串口只读状态。未用旧模块，未触发 R12。

poc/xrdp_r11.c 草案已删全池搜索，64槽发送前空基线、仅接受单个新大端 PD，排除 TX BN，要求 MAC 增量、BBH_RX0 INPKT=1、错误汇总零及含 nonce 的全部60字节匹配。hardware/bcm6856_src/xrdp/bcmbca_xrdp_api.c:28–67,117–174 给出 BN=w0>>14、长度=(w1>>2)&0x3fff、offset=(w2>>6)&127、清槽顺序3/2/0/1。uboot/net_port 同名接收函数只返回 -ENOSYS。rdp_drv_sbpm.c:46–61,108–126 的无上下文 free 用 HEADROOM_SIZE=18，非分配 SA30；硬件 ACK 未验证。27项候选中25项有表值，604/004只取队列0位，非原表全口掩码；未证明共享分发池状态、计数读清和 SA 适配，部署前需核验。配置按实际写入长度回滚。approvals_allowed：未观察到额外批准事件。


## R11 实测：MAC 回环通过，BBH_RX0 分发拒收

CT210 `make -j4`、strip、gzip level 9；vermagic `6.12.120 SMP mod_unload aarch64`。A 在 DSP 配置保护停，现场 `REORDER_CFG=0x00350000` 并非零；B 的 23 项写回读通过，但发包前 `errOR=1` 被 `counters(true)` 转成 `~0U`，触发 `-EIO`，在 SBPM alloc 之前。该汇总不能倒推 B 的具体寄存器。

续跑 C（SHA256 `9877c4666a6e416acd1dd6c22918358372514c52fe86828f2492e0a1836adf82`）改为逐项差值并读两次基线。发送前两次 BBH_RX0 INPKT=0、各项错误=0，FIFO 0/64。TX BN=2047；本帧 GTPKT 3→4、GTBYT 192→256、GRPKT 1→2、GRBYT 64→128。BBH_RX0 `DISPCONG`（+0x11c，原厂 ELF）0→1，INPKT=0；DSP qin/out=0/0、task=0。未见新 PD，未访问候选 RX BN，也未发出 RX free。SA18/SA30 ACK 未验证。`rc=-61`。

现场 Dispatcher 的 FLL head/tail 和 pool size 都是 0，且 23 项未开启 reorder；这与拒收一致，尚不能单独证明根因。原厂启动涉及共享描述符链、池状态和启用顺序；未证明与 GPON 的隔离、链的完整性及活动状态的可回滚性，不盲写、不冲第二次续跑。R12 门禁未通过。

日志：`logs/p2_eth_r11_a.log`、`logs/p2_eth_r11_b.log`、`logs/p2_eth_r11_c.log`。LAN/RX/Core0 恢复 `bad=0`，CMD=`010000d8`，QEGPHY=`0010105f bad=0`；eth0 `UP,LOWER_UP`，临时文件清理并释放 COM3。GPON v0.4.7、010b、4800、LOCKED、0.000 mA；零 Flash 写、未重建 INIT_FREE。`approvals_allowed`：未观察到额外审批事件。


## R11 Dispatcher 专项：代码已补，CT210 构建未完成

按原厂表与 rdp_drv_dis_reor.c:123–153，候选补入 BDRAM 1023 项 next、FLL、公共/保证池及 reorder，限制队列 0 并保留 REORDER_CFG 高位；BDRAM 按专项授权保留，其余表项仍走回滚。没有上机验证。CT210 `/root/r11.MB8Is3gW` 已进入 make -j4，随后停滞，新 SSH 连接返回 `ssh: connect to host 10.0.0.221 port 22: Connection timed out`。取消本地等待，远端退出未确认。未用旧模块，专项 0/2，未操作 COM3、Flash 或 INIT_FREE，未启动 R12。approvals_allowed：用户批准本次 Dispatcher 初始化；未观察到额外工具审批事件。


## R11 Dispatcher 专项 D/E：60B 回环通过，分发计数门槛未齐

旧 CT210 构建目录已不存在；新建目录 make -j4，strip，校验 vermagic 6.12.120，gzip -9，逐端校验传输摘要。D：1023 项 BDRAM 和 33 项 RX 配置读回成功，但 INPKT=0，DISPCONG=1。E 按 data_path_6856.c:910 和 rdp_drv_dis_reor.c:228–246 加队列 0 限额及 QDES 头尾哨兵；SHA256 12ea1f9d0a91278d8927c88605ecd118806aa62f9d5ac3fc0c8c88277dd4d022。

E：GTPKT 5→6、GTBYT 320→384、GRPKT 3→4、GRBYT 192→256；BBH_RX0 INPKT 0→1、DISPCONG=0。FIFO 发前 0/64，新增槽 0，PD 00000000/000000f0/80000000/00000000，TX BN=2047、RX BN=0，长度60，PD offset=0，PSRAM headroom=18。带独立 nonce 的 60B memcmp=0。原厂无上下文 SA18 释放，首次读 ACK=80008001，未对同一 BN 重复试 SA30。

仍缺严格门禁之一：DSP qin/out=1/0、task=0。QDES BFOUT 与实时 task 字段不能直接视为累计完成计数；真实新 PD 证明分发已经发生，但不替代明确要求的计数正值。未为凑数修改统计控制或启动 R12。下一步先从 ELF/source 核实累计出队和任务事件统计模式，再制定采样。

E：RX/LAN/Core0 恢复 bad=0，CMD=010000d8，QEGPHY=0010105f bad=0；专项 BDRAM 按批准保留，未宣称共享动态状态字节级回滚。eth0 UP,LOWER_UP，GPON v0.4.7 / 010b / 4800 / LOCKED / 0.000 mA；日志未见 Oops/Panic；清理 /tmp 并释放 COM3。零写 Flash、禁区或 INIT_FREE，未重启、提交或推送。approvals_allowed：沿用用户 Dispatcher 专项批准，未见额外工具审批。


## R12 A：ethx0 注册/打开通过，收发与卸载验收未通过

- R11 E 按大脑批复正式 PASS；不再以 `qout/task` 瞬时占用为门槛。
- R12 候选 `poc/bcm6856_xrdp_coldboot_net.c` 及 `poc/bcm6856_xrdp_r12_hw.h`。源码核对：单 BN 步长 128 B，RX headroom 18 B，当前帧上限 110 B（MTU 96，未计 FCS）；多 BN 需按 SDK 的 BN connect 链及 GEN45 BN_NUM/BN0/BN1 构建，并单独验证 RX GET_NEXT、有效长度及整个链的释放。当前未实现或宣称支持 512/1400 B。
- CT210 `make -j4` 构建 6.12.120 模块；UTC 2026-12-15 19:43:51.136324158，42432 B，MD5 `f6c76601584942efa7e314efc2957540`，与板端一致。只上传到 tmpfs；未发 INIT_FREE 命令。
- 板端 `insmod`、`ip link set ethx0 up` 成功，日志 `ethx0: opened loopback=1 wire-frame limit=110`。板端无 `timeout`，BusyBox `ip` 不支持 `-s`，因此用户态发包未执行，没有 TX/RX、匹配帧或 SA18 验收值。已修改试验辅助程序使用进程内 alarm 和 sysfs 统计，但未重跑。
- 清理阶段发送 `rmmod` 后串口返回新开机日志，随后 `uptime` 确认重启。未得到旧启动的 `stop ... restore bad=0`，没有 pstore，不能凭新启动日志认定旧启动无 Oops 或把重启直接归因于 rmmod。新启动出现 `WARNING: CPU: 0 PID: 1 at memremap+0x208/0x210`，不是已定位的 R12 调用栈。未主动重启。
- 重启后串口只读核验：模块及 R12 临时文件不在，eth0 `UP,LOWER_UP` 仍属 br-lan，GPON v0.4.7 PLL `0x010b`/CAL `0x4800`/`LOCKED`/`0.000 mA`；COM3 已释放。原始记录 `docs/logs/p2_eth_r12.log`。非环回未测。再次上板前需保留完整串口崩溃尾部并核查 NAPI 停止、BBH/Dispatcher 入口关闭与 Core0 停止的先后关系。
- approvals_allowed：本轮按 R12 批复做 RAM-only 试验，未申请额外工具审批，未写 Flash/MTD、未改 Windows 网络、未提交或推送。


## R12 第 2 轮：冷启单 BN 回环与卸载 PASS

- 修复 `undo[]` 容量少一项：按 `txcfg + rcfg + 8` 分配，并在 `setreg()` 写硬件前检查 `nr`。此前实际需 `txcfg + rcfg + 3`。新增冷启动门禁：仅 `INIT_FREE==0x817fc000` 发一次 `0x01ffc000`；轮询到硬件返回 `0x81ffc000`，再核查 `GL_BAC`。已就绪则复用，其余状态拒绝启动。实测 `817fc000->81ffc000 GL_BAC=0 free=2048`。
- CT 210 `make -j4`，模块 43032 B，构建 UTC `2026-12-15 19:52:20.580269919`，CT、本机和板端 MD5 一致：`9ee8ac1ab23dd444d892694ccbdb4aeb`。
- AF_PACKET 收到 12 帧逐字节匹配，11×60 B + 1×110 B（单 BN 上限），12 个唯一 nonce。sysfs：TX/RX 各 12 帧、各 770 B，双方 drops=0。`ip link set ethx0 down`：`TX=12 RX=12 matches=12 SA18_ACK=12 GTPKT_delta=12 invalid=0 pending=0 fault=0 restore bad=0`。之后 rmmod 成功，模块和临时文件均已清理。
- `boot_id` 前后一致，无新增 Oops/Panic/WARNING；已有早期 `memremap` WARNING 未变化。eth0 恢复 `UP,LOWER_UP`、br-lan forwarding；GPON v0.4.7 仍为 `0x010b / 0x4800 / LOCKED / 0.000 mA`。COM3 已释放。
- 原始日志 `docs/logs/p2_eth_r12_r2.log` 保留脚本 exit 1：内核 printk 插进测试程序 stdout，破坏逐行匹配。离线仅剔除插入的 RX printk 后核验全部 12 个 AF_PACKET 结果，与 `TEST_RC=0`、sysfs 和卸载统计一致；已调整工具缓冲用户态输出，未为修复解析器重跑硬件。非环回、MDIO、多 BN 和标准 MTU 未验收。
- approvals_allowed：仅本轮冷态一次 INIT_FREE 和 RAM-only 加载；无额外审批、Flash/MTD 写入、Windows 网络改动或 git commit/push。


## R13 A1：多 BN 候选已编译，首个 60 B 未收到 RX PD

- SDK `uboot/net_port/drivers/net/bcmbca/xrdp/rdp_drv_sbpm.c:29–106,108–134,195–257,259–319`：PSRAM 步长 128；TX 分配 SA30，CONNECT 为 `from | BIT(14) | (to << 16)`，ACK/READY 检查；GET_NEXT 使用 `+0x24/+0x28`，判 busy、valid、null；SA18 以链头释放整链。`xrdp_tx_sbpm.c:196–220`：BN0 首段在 PD+12，BN1 末段在 PD+8，段数位 14..20、长度位 0..13；1514 B TX 12 BN，RX 在首段偏移为 18 时也需 12 BN。候选先串链后发布 PD；RX 限界、查重复和终结，随后整链释放。MTU=1500 是候选配置，并非验收结论。
- CT210 `make -j4` 新模块 44568 B，UTC `2026-12-15 19:57:27.065808756`，CT/本机/目标 MD5 `dcbc2e9525a5b6b705439a017443e373`。梯度测试器使用不同长度及 nonce，板端 `ethx0` 成功打开。
- A1 复用已就绪 SBPM，打开前 `GL_BAC=17/free=2031`。第一帧 60 B 用户态 `TEST_RC=2`；`GTPKT_delta=1`，没有 RX 帧、匹配或 SA18 ACK，`pending=1 invalid=0 fault=0`；卸载前 `GL_BAC=17/free_bn=2031` 与打开时相同，不能用来证明全部 2048 空闲或多 BN 零泄漏。测试未到 128–1514 B，不把 A1 归因于链格式；首帧就是单 BN。未重置共享池，未补跑门禁 B/MDIO。
- `ip link set ethx0 down` 返回 `restore bad=0`，rmmod 完成；boot_id 不变，未增加 Oops/Panic/WARNING。eth0 `UP,LOWER_UP`、br-lan forwarding，GPON `v0.4.7 / 0x010b / 0x4800 / LOCKED / 0.000 mA`，已清理 RAM 文件并释放 COM3。原始记录 `docs/logs/p2_eth_r13.log`。
- 下一步对比 R12 60 B 首帧同口径，采 UNIMAC GRPKT、BBH_RX INPKT/DISPCONG、Dispatcher 和 FIFO，先定位 RX PD 未出现的层；当前不建议合并主线。
- approvals_allowed：R13 RAM-only；无额外审批，无 INIT_FREE 写入、Flash/MTD 写入、Windows 网络修改、提交或推送。


## R13 A2：链路已到 BBH，FIFO 槽 12 出现非法 PD

- 按批复以起止 free_bn 相等判净占用。仅加只读计数与停机 FIFO 全扫；TX 恢复 R12 的低半字最后发布，保留 PD+4 高半字中的 LAST 和 count[6:2]。GEN45 字段复核：BN_NUM 位 20:14，长度 13:0，BN0/BN1 位 17:0 分别在 +12/+8。没有新增 DSPTCHR 复位写入。
- CT210 `make -j4`，46520 B，UTC `2026-12-15 20:02:21.815602865`，CT/本机/板端 MD5 `1460c91db85f8d33cfa36156e2082408`。
- 60 B 首帧 `GTPKT +1 / GRPKT +1 / GRBYT +64 / BBH_INPKT +1`。BBH 读清诊断窗 `DISPCONG=0`，8 个 RXERR 均 0；DSP QDES `qin 12→13 / qout 10→11`，drop 窗停止采样 `1`；不能当累计差分。打开时 64 槽全空，停机非零仅槽 12，`PD=bc390000/0000ac90/80000000/00000000`，解码 `BN=192740`、`len=11044`，两者越界，不能把它当作真实 60 B PD，不能跳槽后盲目释放。槽 12 与 R12 已消费 12 槽对应，是持久生产者状态线索，不足以证明 FLL/QDES 是唯一根因。
- 用户态 `TEST_RC=2`，TX/RX 完成统计均 0，`pending=1`。A 未通过，B 未启动，无 1514 B 验收。`GL_BAC=17/free_bn=2031→2031`，本轮净占用 0。下次先核实 Runner FIFO 生产者索引、生成 PD 的来源与 Dispatcher 动态状态的复位/初始化语义，再单变量修改；不靠扩大轮询范围或重建共享 SBPM 池掩盖非法描述符。
- `restore bad=0`，rmmod 完成，前后 boot_id 相同，无新增 Oops/Panic/WARNING。eth0 恢复 `UP,LOWER_UP`，GPON `v0.4.7 / 0x010b / 0x4800 / LOCKED / 0.000 mA`，临时文件已清理、COM3 已释放。原始日志 `docs/logs/p2_eth_r13_r2.log`。
- approvals_allowed：R13 RAM-only，无额外审批，未写 INIT_FREE/Flash/MTD，未改 Windows 网络，未提交或推送。


## R13 A3：冷态满 MTU 载荷通过，SBPM 净占用门禁失败

- `rdpa.ko` RU 符号核实：BBH_RX `+0x34` 是 `GENERAL_CONFIGURATION_FLOWCTRL`，`+0x68` 才是 `GENERAL_CONFIGURATION_RXRSTRST`；DSPTCHR `+0x990` 是 `...INTR_CTRL_0_ISR`，不是复位寄存器。Runner `+0x5c` 是 `CFG_PC_STS`，`+0` 为 GLOBAL_CTRL；未找到足以证明 FIFO 生产者独立清零的位域。未把表项当复位脉冲写入，也未推定保留全部 FLL 就能安全复用。
- 按授权仅执行一次 `sync; reboot`。重新进入串口后用已由 CT210 `make -j4` 编译且未改动的 A2 诊断组做冷态对照，CT/本机/板端 MD5 `1460c91db85f8d33cfa36156e2082408`。冷态 SBPM `817fc000→81ffc000`，GL_BAC=0/free=2048；RX、Dispatcher 初始计数均 0。重启阶段输出被宿主 GBK 编码错误截断，但新的 boot_id 和冷态基线均已实测。
- AF_PACKET 梯度 12/12 `exact=1`，两帧 1514 B 完整比对通过，sysfs TX/RX 各 12 帧、5672 B，双方 drops=0；GTPKT+12、GRPKT+12、GRBYT+5720（每帧含 4 B FCS），SA18_ACK=12，invalid/pending/fault=0、FIFO 空。**但 `GL_BAC 0→16 / free_bn 2048→2032`，发生在原生 eth0 重新打开前**，不能归因于 br-lan 背景流量。RX 链头 ACK 数不是 BN 个数；尚未区分 TX 回收、RX 链回收或延迟在途，不手工释放已经移交所有权的 BN。A 未全过，B 未启动，热重开尚未修复。
- `restore bad=0`、rmmod 成功，测试期间 boot_id `ed6fedde-5b8a-411c-b3e1-4dd2aeae03cf` 不变，无新增 Oops/Panic/WARNING；eth0 与 GPON 恢复，RAM 临时文件清理并释放 COM3。原始记录 `docs/logs/p2_eth_r13_r3.log`。后续先按各帧长度分辨 SA30/SA18 回收与 GL_BAC 增量，并确认已知复位的独占作用域再测热重开。
- approvals_allowed：一次软件重启与已批准的冷态 SBPM 初始化，均已执行；RAM-only 加载，无额外审批、Flash/MTD 刷写命令、Windows 网络修改或 git commit/push。


## R13 R4：满 MTU 压测、同模块重新打开及卸载通过；非环回链路门禁未通过

- 保留 SBPM/DSPTCHR/Core0/FIFO 消费者状态跨 `ndo_stop`/`ndo_open`，down 停 timer/NAPI、关 MAC，完整寄存器恢复仅在卸载。`loopback` 参数 0644，只在 open 时采样当次模式。非环回启用按真实 PHYAD1 链路报告 carrier，Clause-22 BMSR 双读与 AUXSTAT `0x19` 只读，不切换 MDIO 总线、不写 PHY 配置。CT210 `make -j4`；49112 B，UTC `2026-12-15 20:17:31.838927110`，三端 MD5 `fa3ca4ea3446b5d069c8ff41f288bbbc`。
- G1 PASS：授权单次软件重启后的同一开机周期，256×1514 B，TX/RX 各 256 帧、387584 B，256 个独立 nonce 全部 exact=1，双方 drops=0，SA18_ACK=256，GTPKT+256。第 16、256 帧后及 down，GL_BAC 恒为 16/free_bn=2032。收发名义 BN 周转量 6144，未见累积泄漏；不把固定 16 个的物理归属判为已证。
- G2 PASS：不卸载直接 down/up。梯度 12/12 exact，TX/RX 各 5672 B，drops=0，SA18_ACK=12，GL_BAC=16、free_bn=2032 不变；FIFO 消费者从 0 到 12。
- G3 未通过：非环回模式成功打开；PHYAD 1/3/4 `BMSR=79c9/79c9 AUXSTAT=1000`，PHYAD2 `0000/0000 AUXSTAT=0000`（不当作有效链路），4 口未见 link up，速率/双工不可判。三帧已从 AF_PACKET 提交，但 Linux `tx_dropped=3`，`GTPKT_delta=0`；无 carrier 时不强制发包、不伪造链路。需接通 p0 对应铜口，使 PHYAD1 实测 link up 后复验。
- G4 PASS：down 无 MAC disable 错误，rmmod `exit restore bad=0`，四项测试期间 boot_id `5cced517-8700-4f70-bfad-4136188ece31` 前后一致。启动时已有 memremap WARNING，测试未新增 Oops/Panic/WARNING；eth0 回到 UP,LOWER_UP，br-lan 转发恢复，GPON v0.4.7 `010b/4800/LOCKED/0.000 mA`。RAM 临时文件已清理，COM3 已释放。全轮脚本按 G3 失败退出 1。原始日志 `docs/logs/p2_eth_r13_r4.log`。
- approvals_allowed：本轮一次授权 `sync; reboot`、冷态 SBPM 初始化与 RAM-only 测试；无额外审批、Flash/MTD 刷写命令、Windows 网络修改或 commit/push。


## R14A：周期 MDIO 部分实现并实测；R14B 未解锁

- 本地 `0004-arm64-dts-bcmbca-add-tewa-1000g.patch:333–341` 描述 CFE p0 及 XRDP 节点，不声明四个插孔至 PHY/UNIMAC/BBH/VIQ 的映射。SDK `32+(port<<6)` 只确定目标 BB 编码；不能证明板级布线或该微码已完整配置额外队列。PHYAD2 仍读全零，不认作有效端口。没有臆造 p1..p3 映射、速率配置或扩大写入范围。
- 候选增加 1 秒 delayed_work：仅非环回时执行只读 C22 BMSR 双读及 AUXSTAT，日志仅在状态变更时打印，停止时同步取消；保持已验证范围内的 p0 千兆全双工策略。CT210 `make -j4`，最终产物 50424 B，UTC `2026-12-15 20:27:29.032617484`，CT/本机/板端 MD5 `e0fb7abba0e6545d105d7d26cf766bf7`。
- 非环回实测 PHYAD1/3/4 `BMSR=79c9/79c9 AUXSTAT=1000`，均无链路；PHYAD2 `BMSR=0 AUXSTAT=0` 不可用，carrier=0。前两次串口自动化因首次异步 printk 插入应答而早停，最后候选将首次轮询也延迟一秒，完整跑到环回。
- 最终暖态重新加载后，梯度首帧 `GTPKT +1 / GRPKT +1 / GRBYT +64`，但 `BBH_INPKT=0 DISPCONG=1`、Dispatcher `qin=268/qout=266` 未变、FIFO 空。12 帧回归未过；跨完整 rmmod 后重新初始化仍有遗留状态，不能用 R13 同模块 down/up 结果代替。未额外重启或写复位寄存器。
- `GL_BAC=16/free_bn=2032` 起止一致，`exit restore bad=0`，boot_id 不变，无新增 Oops/Panic/WARNING；eth0 恢复 UP,LOWER_UP，GPON v0.4.7 `010b/4800/LOCKED/0.000 mA`，临时文件已清理、COM3 已释放。原始日志 `docs/logs/p2_eth_r14a.log`。
- 14A 未通过，未改本地 0006 或 CT210 906、未同步 GPON 源码、未构建或声称产出 cb7 镜像。需要逐口插线对照 PHYAD、MAC/BBH 计数与源端口，并解决完整卸载后的 Dispatcher 初始化，再进入 14B。
- approvals_allowed：仅 CT210 编译和 RAM 模块验证；无额外审批、重启、Flash/MTD 或 Windows 网络修改、commit/push。


## R14B：CT 210 离线编译、打包及解包验证通过，未上板

- 按大脑批复，完整暖态 rmmod/reload 与四铜口板级实插不作为本次离线打包门槛。`0006-bcm6856-xrdp-eth-coldboot-v108.patch` 替换旧 CFE RX 环实现，CT 210 同步路径 `target/linux/bcm4908/patches-6.12/906-bcm6856-xrdp-eth-diagnostic-driver.patch`；旧补丁保留 `/root/backup_906_v109.patch`。新补丁纯 LF，SHA256 `5c91cbd428346feacfb1c3615a0f39e54dfa9a07287b54b5c030706c46fa4cae`。在独立的干净 Kconfig/Makefile/驱动基线上 `git apply --check` 通过，OpenWrt 重新应用 906 成功，`CONFIG_BCM6856_XRDP_ETH=y`、DTS `brcm,bcm6856-xrdp-eth` 匹配。
- cb7 采用内建 platform_driver、默认 eth0/MTU 1500、MAX_FRAME 1522、DT MAC 优先、默认非环回；保留标准 ARP，移除 CFE 0x0127e4c0 和旧 memremap 调用。仅 p0 已知路径，按 PHYAD1 链路与 10/100/1000 协商同步 MAC，PHYAD 1..4 状态记录。RX 坏 PD 清槽前进、计 rx_errors，对经边界和链检查的 BN 尝试 SA18；TX pending 时 250 us 轮询，空闲 1 ms，超时只在硬件交还描述符后恢复，不覆盖仍归硬件的链。未验证硬件永久卡住时的复位恢复，也未声称 4 口映射/VLAN/实线已验收。
- 使用 `make -j4 V=s target/linux/clean`、`target/linux/compile` 和全量 `make -j4 V=s`，流水线退出 0。日志 `/root/cb7-stage/build.log` 有三个被 make 忽略的 TF-A/U-Boot 安装目标 `rmdir` 诊断，非驱动编译或镜像打包失败，不宣称日志字面零 error。新 vmlinux SHA256 `72081d7b6460ed71fa75aa1f0270520eb07e2df32b950853435bb21eb08779b0`。
- GPON：用户给出的 `e6900c54de1430db7b6006d2936f11f372bf520881b129390b6b787da2454f79` 是已审计的 54,600 B `KCFLAGS=-DGPON_RAM_047` 试验模块的 SHA256，不是 C 源码。实际同步的仓库源码为 `711284ea5f2405ad819aa3173d0e68c464320ff005a2c9739671c3cfe7349d0d`，与 CT210 `/root/bench47.izxqZ7kN/bcm6856_gpon_rx.c` 字节一致；旧 CT 源在 `/root/cb7-stage/gpon.previous.c`。从本次 UBI 根文件系统提取的模块字符串为 `v0.4.7-phase1.14-cb6`，SHA256 `195bd8207d6a3bc03ca787d6d87834162484571d4aa6f3708375e3a289f751fc`。未改包编译选项或 autoload，`90-bcm6856-gpon-rx` 内容仍只有 `bcm6856_gpon_rx`，不得视为已验证的 38 步锁相启动配置。
- CT210 `/root/cb7out/` 产物名共同前缀 `openwrt-bcm4908-generic-tianyi_tewa-1000g-`：
  - `initramfs.bin`：28,276,744 B，UTC `2026-12-15 20:44:46.444532004`，SHA256 `878b57daa60fe2ba29bfadd62f36fc1fb27a89f54abd4804051e384c51592263`。
  - `squashfs.ubi.bin` 与 `cfe.ubi.bin`：各 13,238,272 B，UTC `2026-12-15 20:44:51.985569667`，SHA256 `704c5e7f2607e6304f7941e9f11734ecc20e3b7b50f77317c744a570bb59d0f0`，字节完全一致。
- 最终 initramfs 直接验证 cb7 存在、cb5 不在。UBI CRC 与 CFE bootfs 记录核验通过，拆除 Broadcom 20 B 封装后解压 LZMA，实际 UBI 内核 SHA256 `bffcecf6dfd3d880573bde1b88a3afdb9c4bebc04e9ba75f87aafc4ae45af53c`，同样含 cb7、不含 cb5。仅离线验证，未证明 RAM 启动后的 GPON 锁相、旧路径 WARNING 消失、实线吞吐或 Flash 门禁。
- approvals_allowed：仅操作 CT210 构建树及离线镜像；未碰 COM3、光猫、重启、Flash/MTD、Windows 网络或 git commit/push。


## R15：无 TFTP 冷启确认当前铜口走 PHYAD1/p0，但仅协商百兆

- R15 RAM 模块从 cb7 数据面同步：保留 ARP、MTU 1500/帧上限 1522、坏 RX PD 回收须先验证链、推进槽位并记错误、pending 250 us/空闲 1 ms、描述符交还后超时恢复，以及 1 秒只读 MDIO 与 10/100/1000 MAC 配速。CT210 `make -j4`，52232 B，UTC `2026-12-15 20:50:22.998819592`，CT/本机/板端 MD5 `f9b452edf77016922bd46bad37f19b11`。
- 只执行一次授权 `sync; reboot`，默认启动当前板端系统，无 CFE TFTP 交互；新 boot_id `3a67c645-466d-4fa6-b915-fc22da0ce685`。首段串口上传受启动期 printk 插行干扰，在同 boot_id 取消 ash 续行提示后恢复上传，没有二次重启。仅向 `/tmp` tmpfs 写模块。原生 eth0 down，ethx0 加入 br-lan，确认桥上原有 192.168.1.1/24。
- Windows `Get-NetAdapter`/CIM 只读调用返回拒绝访问；通过 .NET NetworkInterface 和 netsh 只读取证：Realtek PCIe GbE Family Controller（以太网，既有 192.168.1.2/24）从 Down 变 Up，`Speed=100000000`。板端 108.305305 打开后约 5.18 s，PHYAD1 `BMSR=79e9/79ed AUXSTAT=ed3c link=1 speed=100 duplex=full`，PHYAD3/4 未见 link，PHYAD2 全零。随后 ethx0 加入 forwarding。p0 UNIMAC GTPKT/GRPKT 各 +1、BBH_RX0 INPKT +1，Linux TX/RX 各 1、SA18_ACK=1。锁定当前所插链路 PHYAD1/p0/BBH_RX0，不推断其他物理口。探活首次读取 carrier 时协商尚未完成，后续驱动与 Windows 的同窗证据仅证明百兆，不证明千兆。
- 千兆硬门禁不满足；未运行 ping、SSH、13 MB SCP。Windows 侧已准备 13107200 B 测试文件 SHA256 `cd8f15386f9beb74084da54d5b039fa7d4b11f7189d67b07a69d9f1b83675ae9`，未向板端上传。未判定大流量零泄漏；本轮 `free_bn 2032→2032`、invalid/pending/fault=0。
- 门禁 4：`exit restore bad=0`，同一 boot_id，未新增 Oops/Panic/WARNING；板端 eth0 恢复 UP,LOWER_UP，GPON v0.4.7 `010b / 4800 / LOCKED / 0.000 mA`，临时文件清理、COM3 释放。原始日志 `docs/logs/p2_eth_r15_cable.log`。后续用已知可达千兆的四对网线复验，再只读核对双方 1000BASE-T 广告/协商，待 carrier 稳定后跑四级门禁；本轮不再重启或强制速率。
- approvals_allowed：仅一次软件重启与冷态 RAM 验证；未修改 Windows 网卡配置，未写 Flash/MTD 或光口寄存器，未提交或推送。


## R15 第 2 轮：确认本端通告千兆；实线百兆转发可见，受控 IP/SCP 未执行

- CT210 `make -j4` 构建 53184 B，UTC `2026-12-15 20:56:57.280499555`，CT/本机/板端 MD5 `993e8f6f2b62ae55f985d48eacb133a6`。授权一次 `sync; reboot`，默认启动，无 TFTP；`boot_id=4a83290c-d5a1-45d4-92ff-11a66685b04f`。后续恢复都沿用此 boot_id，无第二次重启。
- PHYAD1 实测 `BMCR=1140 BMSR=79ed ANAR=0141 ANLPAR=cde1 CTRL1000=0e00 STAT1000=0000 AUXSTAT=ed3c`。`CTRL1000[9]=1`，板端广告 1000BASE-T Full；`STAT1000[11:10]=0`，当次未见对端千兆能力。Realtek 只读注册项 `*SpeedDuplex=0`，驱动枚举明确为“自动侦测”（另有“1.0 Gbps 全双工”选项），未配置强制百兆。两侧证据缩小到千兆通告/训练未达成，尚不能只凭这些寄存器在网线、接触、对端 PHY 行为间定因。`UNIMAC p0 CMD=010000d7 speed_field=1 duplex=full`，与 100 Mbps Full 一致。
- ethx0 实际进入 br-lan forwarding，后台流量 Linux TX=7/RX=47、GTPKT +7、GRPKT +47、BBH_INPKT +47、SA18_ACK=47；invalid/pending/fault=0，GL_BAC=16/free_bn=2032 起止一致。不是压力数据。串口异步 printk 打乱开口命令开始标记；结束标记 `__R15E__0` 和后续 dmesg 均证实开口成功，但脚本仍进入清理。**ping、SSH、13 MB SCP 均未发起**，无 RTT/吞吐/SHA256 对端结果。本轮最后打开后 FIFO 消费者已达 47，完整卸载后不再用未验收的暖态重载冒充冷态；未追加未经批准的重启。脚本已改为开口指令仅检结束码、再查询真实 carrier（未对其重跑）。
- 门禁 4 通过：`exit restore bad=0`，`boot_id` 不变、无新增 Oops/Panic/WARNING，eth0 恢复 `UP,LOWER_UP`，GPON `v0.4.7 / 010b / 4800 / LOCKED / 0.000 mA`，临时文件已清理且模块不在，COM3 已释放。原始日志 `docs/logs/p2_eth_r15_r2.log`。
- approvals_allowed：一次授权软件重启和 RAM 验证；无 Flash/MTD 写入、GPON 光口操作、Windows 网卡配置修改或 commit/push。


## R15 第 3 轮：百兆实线 SSH/SCP 通过，Windows 默认 ping 未通过

- 复用上一轮 53184 B 模块，MD5 `993e8f6f2b62ae55f985d48eacb133a6` 三端匹配，未重编。按批准一次软件 `sync; reboot`，无 TFTP；本轮验证阶段 boot_id 一致。`ethx0` 以 MTU 1500 加入 br-lan；PHYAD1 `BMSR=79ed CTRL1000=0e00 STAT1000=0000 AUXSTAT=ed3c`，`UNIMAC p0 CMD=010000d7`，板端 carrier=1，Windows Realtek Up/100000000 bps，100 Mbps 全双工。
- 门禁 1 未过：Windows `ping -4 -n 5` 五次均本地 `PING: transmit failed. 常见故障。`，5 发 0 收，100% 损失，无 RTT。该命令未绑定源地址；后续 SSH/SCP 明确绑定了 `192.168.1.2`，不能把 ping 的本地发送失败当成光猫丢 ICMP。
- 门禁 2 PASS：绑定 `192.168.1.2` SSH 实际到达 `192.168.1.1`，返回 uptime、`/tmp` tmpfs 剩余 217.1 MiB、`ethx0 UP,LOWER_UP mtu 1500 master br-lan`。
- 门禁 3 PASS：绑定同一源地址执行 `scp -O`，板端精确 13107200 B，双端 SHA256 `cd8f15386f9beb74084da54d5b039fa7d4b11f7189d67b07a69d9f1b83675ae9`。从 SCP 开始至板端大小/哈希核对及删除结束约 2.000 秒（端到端 6.554 MB/s，非纯链路吞吐）。包统计（压测前→后）：RX packets 63→9670、bytes 7450→13664410；TX packets 27→3413、bytes 3448→211688；RX dropped 3→3、TX dropped 0→0、RX/TX errors 均 0。新增 9607 个 RX 帧含后台与协议开销，未抓包逐帧断言都为 1500 B TCP。压力中 `GL_BAC=23/free=2025` 出现过，停机回到 `GL_BAC=16/free=2032`，与开口基线相同；`SA18_ACK=9670`、RX FIFO 空，未观察到净 BN 泄漏。
- 门禁 4 PASS：`exit restore bad=0`，测试阶段 boot_id 不变、无新增 Oops/Panic/WARNING，eth0 恢复 UP,LOWER_UP，GPON v0.4.7 `010b / 4800 / LOCKED / 0.000 mA`，临时文件均已清理、COM3 已释放。原始日志 `docs/logs/p2_eth_r15_r3.log`。千兆及 Windows ICMP 门禁仍未通过。
- approvals_allowed：一次授权软件重启与复用 RAM 模块验证；无 TFTP、Flash/MTD 写入、GPON 光口操作、Windows 网卡配置修改、提交或推送。


---

## 2026-12-16 Final Production `cb7` (`/dev/mtd1`) True Hardware Cold-Boot Verification

- **Flashed Partition**: `/dev/mtd1` (`rootfs_update`, 488/488 PEBs via `ubiformat` from RAM `uImage` initrd); `mtd0` (`nvram`), `mtd2` (stock `rootfs`), `mtd3` (`saf`), `mtd4` (`data`) 100% untouched.
- **Image Identity**: `openwrt-bcm4908-generic-tianyi_tewa-1000g-squashfs.ubi.bin` (`13,238,272 B`, SHA256 `3d0acd1827b99b1e64dd6be6b7278efdb6a8c557db6e117b91c4dbecc05f6038`) + `bcm6856_gpon_rx.ko` (`-DGPON_RAM_047`, SHA256 `0941117149aaeb6b2dc9368f481684e5ca6b46c1f1d7a8930e6a082a223ed4b2`).
- **Three True Cold-Boot Root Fixes Verified on Real Silicon**:
  1. `mainline_6.12_patches/0004-arm64-dts-bcmbca-add-tewa-1000g.patch`: fixed `chosen.bootargs` from `ubi.mtd=rootfs` to `ubi.mtd=rootfs_update` (matches `/dev/mtd1`).
  2. `mainline_6.12_patches/0006-bcm6856-xrdp-eth-coldboot-v108.patch`: ported `cb5`-verified `xrdp_pmc_bringup()` into `cb7_probe()` to power XRDP (`0x100a..0x1012`) + WAN (`0x1013`) on pure NAND cold boot (resolving `open_net+0x254` `synchronous external abort`).
  3. `openwrt_packages/bcm6856-gpon-rx/src/Makefile`: added `ccflags-y += -DGPON_RAM_047` so all 38 whitelisted RX PMI steps and `POR 200us release 20/10/08/04/02` run automatically on cold boot (`serdes_rx_45=1`), achieving desktop PLL lock `0x010b` / `CAL_STATUS=0x4800` with 5-layer TX kill-switch `LOCKED` (`TX_Bias=0.000 mA`).
- **7/7 Production Gates Passed on Pure Hardware Power-Off Cold Boot (`mijia_plug.py cycle --delay 5`, ZERO CFE TFTP)**:
  - **Gate 1**: `ubi.mtd=rootfs_update`, `XRDP cb7: PMC cold-boot bringup`, `BCM6856 XRDP Ethernet v3.0.0-cb7`, `SBPM INIT_FREE=817fc000->81ffc000 GL_BAC=0 free=2048`, `eth0` `UP,LOWER_UP`, `carrier=1`, `br-lan 192.168.1.1/24`.
  - **Gate 2**: ONT↔Host `ping` 5/5 (0% loss), wired `ssh` PASS, full `MTU=1500` `13,107,200 B` `scp -O` in `11.563 s` (`1.134 MB/s`, exact SHA256 `cd8f15386f9beb74084da54d5b039fa7d4b11f7189d67b07a69d9f1b83675ae9`).
  - **Gate 3**: LuCI `uhttpd` running, `http://127.0.0.1/` returns `<!DOCTYPE html>`.
  - **Gate 4**: GPON `v0.4.7-phase1.14-cb6`, `POR 200us release 20/10/08/04/02 verified`, `38/38 PMI guards passed`, `PLL_LOCK=0x010b (bit8=1)`, `CAL_STATUS=0x4800 (cal_done=1)`, `overall : LOCKED`, `TX_Bias = 0.000 mA`, `serdes_rx_45=1`, `gpon-fiber-logger.sh` running.
  - **Gate 5**: 2.4G Wi-Fi AP `OpenWrt-TEWA1000G` (`phy1-ap0` `UP,LOWER_UP`, `br-lan`).
  - **Gate 6**: `dmesg` `CLEAN_ZERO_ERRORS` (0 `memremap` WARNING, 0 `gpio-keys-polled` error, 0 Oops/Panic/BUG).
  - **Gate 7**: `/tmp` clean, all 5 MTD partitions intact; full log archived at `docs/logs/cb7_mtd1_coldboot_verify.log`.
