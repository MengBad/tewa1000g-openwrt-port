# cb6 实测：1B，INST 可写，CPU-TX 未通

COM3 115200，6.12.120，既有启动会话（未重新断电）。原文见 logs/p2_eth0_coldboot_7slot_test.log。87770 B gzip 双端 MD5 c4e97b2ba11edee82b70cf3be6dd0b05，解压后再次比对。三臂均已卸载。

- arm=0：QM_RST=deadbeaf GLOBAL=01015e00 WAKEUP=00000000 PC_STS=00000001 GTPKT=00000000。
- arm=1：[2443.651033] words_checked=65536 mismatches=0 VERIFIED。仅证明 INST 回读；QM_RST=deadbeaf 不证明停核成功，PC_STS 前后均 1，未证实活跳。
- arm=2：[2462.651585] doorbell after=00000001 consumed=0 GTPKT 00000000 -> 00000000 delta=0。PC_STS=1。无 Oops/Panic 命中，LOCKED，TX_Bias 0.000 mA。临时文件已清理；卸载不恢复微码或门铃。

## 1B 对照与止损

uboot/net_port/drivers/net/bcmbca/xrdp/data_path_6856.c:605,1134 的 0x40d00000 为 0102bb00→0102bb01，现场 GLOBAL=01015e00，末位和高位都不同。不能把仅翻 bit0 当成已确认安全的启动条件。runner_drv/rdp_drv_rnr.c:59–78,124,216 涉及 DDR/PSRAM DMA 基址、大小、静态偏移及上下文，探针未建立这些配置，也未建立与该 image 配套的 RDD 线程入口、队列和 BBH 映射；并非已证明现场这些项全为零。poc/xrdp_coldboot_eth0_init.c:287–298 写固定 SBPM PD，未把 ARP DMA 地址编码进 PD，也没有把 ARP 写入对应 BN，故不能认定已发出真实 ARP。无可靠单项补写，补测 0/1；未重放表、未操作 PMC/RC 或禁区。下一步先核实全局使能字段、线程上下文和有效 BN 归属。

## 第 2 轮：驻留 INST + PRED 全匹配，GEN45 描述符非空，启核前止损

CT210 make -j4、strip，SHA256 3d9f950c2d520b1800109c0cbefe3a92e4a5ef7bd64e086f093908cdaeda7e0f。poc/xrdp_coldboot_eth0_init.c 默认包含 xrdp_eth_round2.h。既有启动会话，kick=1 仅一次。串口日志 logs/p2_eth_round2.log。

```text
[ 3386.436858] XRDP_R2 before GLOBAL=01015e00 PC_STS=00000001->00000001 transitions=0 wake=00000001
[ 3386.446728] XRDP_R2 GTPKT=0 PD=6034c307/1717ab8e/a2ff9ffa/731df5e0 BB=9ac066df DDR=00000000 PS=00000000
[ 3386.482838] XRDP_R2 INST=65536 PRED=4096 mismatches=0
failed to insert (null)
RC=255
```

按 GEN45，0x1717ab8e & 0x3fff=0x2b8e，超过 2048，不能视为空闲或证明为真实排队帧。GLOBAL 值通过，PD 检查触发 -EBUSY，insmod 返回 255，未写 GLOBAL、未申请 BN、未发布 ARP、未敲门铃。wake=1 是前态，GTPKT=0 只是基线。本轮未测到使能后状态。无 Oops/Panic/PMI 错误命中。临时探针已删除，LOCKED / TX_Bias=0.000 mA。

- bcmbca_xrdp_rnr_recover.c:35–38 对应 core0 82d00000/+4/+5c。data_path_6856.c:605–612 以 1000 为步长，82d04000 对应 core4；1134 仅 core0 末位置1。bit0 是使能候选，旧 82100004 的 deadbeaf 无法证明真实复位；缺少生成字段表，不宣称已解出 15e/2bb 或 PC 位域。现场 +44/+4c 均0，原表211–212 分别826/4，不能据此盲写。
- rdd_data_structures.h:44–47,63–80 与 rdp_drv_sbpm.c:34–36,64–72,136–167,211–214：6856 SBPM 82d99000，+4 写 30<<14，+8 ready31 valid0 BN[14:1]，PSRAM=82600000+128*BN，BN<2048。单帧 BN0=BN1，数量1。xrdp_tx_sbpm.c:196–220 对应 core0 +50 大端 PD、+dc BB=32、最后发布长度，再敲 +4。静态实现未越过门禁，不能声称硬件成功。
- 下一步先确认七槽 image 与 GEN45 表布局是否匹配、上下文初始化和 SRAM 所有权，不能强清随机 PD。尚未证明 DDR/PS 配置及位0足够；不应直接重跑 kick。

## 第三轮：core0 前置回读失败，未启核（1/1）

CT210 make -j4，poc/xrdp_r3.c，SHA256 51e20c5df8e1ded31688088336d32767287c6c2270e1f6b9c5b5a9c91d30d87d。非重新断电。rdp_drv_rnr.c:110–125 与 data_path_6856.c:27–32 对应数据 82c00000+4000、上下文 82c18000+800（十六进制字节数）。未找到 rdd_data_structures_auto.h。旧 PD 跨轮稳定，不能由停核/基址零证明从未初始化。驻留槽0与启动表非同一指令镜像，因此仅 core0 暂装同表178条稀疏指令和配套上下文，保留 PRED。表211–212、605、1134给出 +4c=4、+44=826、0102bb00→0102bb01；最后只变 bit0，其他字段未独立解码。

停 eth0，RTNL 下备份，写数据、指令、上下文、基址和停核字。没有 verified 行，故三段内存至少一段回读失败；未打印首错，不能定位哪段，也不能证明完整回滚。执行了原内容回写，GLOBAL 恢复，基址写回零但未读验。未申请 BN、未发 ARP、未敲门铃。下次先记录三段首错 offset/expected/actual 与独立回滚状态，核对 context 保留位。接口恢复 UP，探针未驻留，四个临时文件已清。原日志 logs/p2_eth_round3.log。

```text
ip link show eth0; dmesg | grep -Ei "XRDP_R3|Oops:|Kernel panic| BUG:|PMI.*fail|write error" || :
2: eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc fq_codel master br-lan state UNKNOWN qlen 1000
    link/ether c4:a1:51:0f:16:d2 brd ff:ff:ff:ff:ff:ff
[ 4106.668232] XRDP_R3 before GLOBAL=01015e00 PC_STS=00000001->00000001 transitions=0 wake=00000001
[ 4106.676976] XRDP_R3 GTPKT=0 PD=6034c307/1717ab8e/a2ff9ffa/731df5e0 BB=9ac066df off44=00000000 off4c=00000000
[ 4106.696945] XRDP_R3 INST=65536 PRED=4096 mismatches=0
[ 4106.709722] XRDP_R3 restored=01015e00 GTPKT=0 rc=-5
gpon-watch | grep -E 'overall|TX_Bias'
overall : LOCKED  (killswitch_verify=1, TX_DISABLED=YES)
   TX_Bias  (0x64) = 0.000 mA  (0 uA)  <-- LASER NOT BIASED (expected for RX-only)
cat /sys/kernel/debug/bcm6856_gpon_rx/serdes_pmi
SerDes PMI read-only diagnostics (dev=0x800, WRITE never set)
  PLL_LOCK    reg=d128 : 0x010b (PLL_LOCK bit8=1)
  CAL_STATUS  reg=d01e : 0x4800 (cal_done=1)
  CDR_INTEG   reg=d005 : 0xa04c (-24500 signed, RX PPM)
  RX_DIG_80   reg=d080 : 0xc074 (cal_done=0)
  RX_CFG_92   reg=d092 : 0xa804 (cal_done=0)
  RX_COMMON70 reg=d070 : 0x5003 (cal_done=0)
  FRAC_B7     reg=d0b7 : 0x432c (cal_done=0)
  FRAC_B8     reg=d0b8 : 0x8c70 (cal_done=0)
  CTRL_B9     reg=d0b9 : 0x0000 (cal_done=0)

```
