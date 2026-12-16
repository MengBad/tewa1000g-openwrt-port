# M2 · TEWA-1000G XG-PON1 下行同步

2026-12-16（主机日期），cb7 / Linux 6.12.120，v0.5.3-xgpon1-rx-cb7。无参数加载后 30.18 秒内 10/10 点同步，指定错误计数为零。O2-Standby 为 RX 同步显示标签，未验证 ONU 注册、上行、冷启或长期误码率。

## 从锁相到同步

- 前期板级记录将 SCTY GPON_28L95 识别为 GN28L95，按 10G 下行、2.5G 上行非对称规格选择 XG-PON1。本轮没有独立复核芯片丝印或上行能力。
- 前期 Run4 在 −200、−100、0、+100、+200 ppm 下记录 CDR_INTEG 为 −12682、−6006、+712、+7426、+14164。端点平均步进 6711.5，距理论 6710 约 0.022%，0.1% 量级描述仅指平均斜率。
- v0.5.1 先设置接收时钟，再启用 NGPON_GEARBOX_RX（0x82db20bc），延时后访问 NGPON_RX（0x82db4000）。v0.5.2 比较五组配置，Z04 两次 BIP 均为零。v0.5.3 默认 xgpon_mode=1、d080_val=0xc000、ngpon_mac_mode=0、ploam_filt=1，实测 RCVRCFG=1。GPON 模式保留 0xc074。

## 实测

停 logger，加载后等 2 秒，读取 ngpon 排清启动计数。SAMPLE0 不计入总量。按约 3 秒间隔读取 ngpon 一次，随后检查熔断、光功率与 SerDes。时间来自 uptime，设备墙钟与主机不一致。status 和 rx_sync 不读取 XG PM。按读清语义汇总，不将相邻 PM 读数相减。

| 点 | 秒 | RCVRSTAT | ΔSFC | BWMAP_CORRECT | DEL_PASS_PKT | CDR | RX dBm | PLL | PLP_VALID_BCST |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 3.01 | 7 | 24044 | 577056 | 13900 | 700 | -21.5 | 0x010b | 0 |
| 2 | 6.02 | 7 | 24152 | 579554 | 13708 | 792 | -21.6 | 0x010b | 4 |
| 3 | 9.04 | 7 | 24151 | 579624 | 14251 | 698 | -21.5 | 0x010b | 0 |
| 4 | 12.06 | 7 | 24149 | 579482 | 13670 | 702 | -21.5 | 0x010b | 4 |
| 5 | 15.08 | 7 | 24151 | 579530 | 16501 | 712 | -21.5 | 0x010b | 4 |
| 6 | 18.1 | 7 | 24150 | 579600 | 14133 | 728 | -21.6 | 0x010b | 0 |
| 7 | 21.12 | 7 | 24147 | 579434 | 13649 | 706 | -21.6 | 0x010b | 4 |
| 8 | 24.14 | 7 | 24153 | 579534 | 15750 | 700 | -21.5 | 0x010b | 0 |
| 9 | 27.16 | 7 | 24151 | 579530 | 14965 | 706 | -21.5 | 0x010b | 4 |
| 10 | 30.18 | 7 | 24151 | 579624 | 14460 | 720 | -21.5 | 0x010b | 0 |

累计 ΔSFC 241399（约 7999 帧/秒），BWMAP_CORRECT 5792968，DEL_PASS_PKT 144987。FRAME_SYNC、XGEM_SYNC、PONID_CONSIST 各 10/10。PLP_VALID_BCST 20，PLP_VALID_ONUID、PLP_MIC_ERR 均为 0，未触发关闭过滤对照。只验收计数。

各窗口 SYNC_LOF、BWMAP_HEC_ERR、HLEND_HEC_ERR、DEL_LCDG、PONID_HEC_ERR、XHP_HEC_FIX、FEC_BIT_ERR、FEC_SYM_ERR、FEC_CW_ERR、FEC_UC_CW、FS_BIP_ERR 均为 0。

## 安全与部署

10/10 点六重熔断校验通过，FORCE_LBE=0x0d、CFGNGPONTXCLK=0、LASER_OE=0、TX_Bias=0.000 mA。第六项校验时钟选择位，不访问 NGPON_TX。监控脚本标题仍写 5 项，以实际 FUSE 6 行为准。logger 已恢复。

仅通过 UBIFS overlay 文件替换，无裸 MTD 操作或重启。模块 /lib/modules/6.12.120/bcm6856_gpon_rx.ko 的 SHA256 为 043254f9c400d1d1ff099738fbe6663de78456d9a1d5d04f7a83f92541174839。旧版同目录 .ko.v047.bak 的 SHA256 为 0941117149aaeb6b2dc9368f481684e5ca6b46c1f1d7a8930e6a082a223ed4b2。回退时先停 logger，核对备份，卸载驱动，用备份副本替换模块并加载，复查熔断与偏置后恢复 logger。
