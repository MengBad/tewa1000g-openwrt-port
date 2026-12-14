# cb5 真断电冷启验收报告（overlay 修复 + 外设现状）

> 时间：2026-12-15 · 镜像：cfe.ubi.cb5.bin（SHA256 5028d30eda7567fa74976dd56ebcbf52b93d88648883890b7c91e307a5b343ee）
> 状态：Boot image=0（OpenWrt 25.12 / Linux 6.12.120），未触碰 mtd0/mtd2/mtd3/mtd4
> 证据：docs/logs/m1_cb5_coldboot.log、docs/logs/m1_cb5_serial_verify.log、本轮 COM3 实采

---

## 一、里程碑状态

| 项 | 状态 | 证据 |
|---|---|---|
| cb5 双域 PMC 上电 | 通过 | 0x100a..0x1013 上电成功，零 Panic/External Abort（前序实机日志）|
| gpon-watch v0.4.1-phase1.8-cb5 | 通过 | 五重熔断 LOCKED、TX_Bias=0.000 mA、LOF=1、O1-Initial |
| /overlay 修复 | 通过 | ubiupdatevol -t 后冷启，/dev/ubi0_3 以 ubifs 挂到 /overlay |
| /etc/config/network 自动生成 | 通过 | 冷启后文件存在，含随机 dhcp_default_duid/ula_prefix |
| eth0 链路 | 部分 | 设备侧 UP + br-lan forwarding；GTPKT probe p0 stuck；Windows 侧 ping 不通 |
| Wi-Fi 2.4G | 通过 | b43-phy1 BCM43217 固件加载、phy1-ap0 起来 |
| Wi-Fi 5G | 不支持 | b43-phy0 BCM4352 AC PHY 不支持（error -95）|
| USB | 驱动就绪 | cdc_ether/cdc_ncm/rndis_host 注册 |
| LED | 无 | /sys/class/leds 为空（无 LED 驱动导出）|
| PCI | 4 设备 | 0000:00:00.0/01:00.0、0001:00:00.0/01:00.0 |

## 二、/overlay 修复前后对比

修复前（cb5 首次冷启）：
- UBIFS error (ubi0:3): ubifs_read_node: bad node type (255 but expected 6) at LEB 0:0
- mount_root: failed to mount -t ubifs /dev/ubi0_3 /tmp/overlay: Invalid argument
- 主机名 root@(none)，/etc/config/network 未生成，无网络

修复动作（零重刷）：
- 串口执行 ubiupdatevol -t /dev/ubi0_3（前序会话在未挂载态执行，WIPE_RC=0）
- 本轮收尾复核时卷已挂载为 ubifs，再次 ubiupdatevol -t 报 -16 Resource busy
  （预期：已挂载卷不可打开字符设备擦除），即 overlay 已自愈、无需再擦
- mijia_plug.py cycle 真断电冷启，不发 ty/p

修复后（本轮实采）：
- mount | grep overlay → /dev/ubi0_3 on /overlay type ubifs (rw,noatime,...) + overlayfs:/overlay on /
- 主机名 root@OpenWrt，/etc/config/network 存在且自动生成
- /etc/config/network：br-lan 含 eth0、静态 192.168.1.1/24、随机 duid/ula_prefix

根因：scripts/tewa-cfe-pack.py 给 rootfs_data(vol 3) 写入了 1 个填 0xFF 的已映射 LEB（VID header + 空数据），
UBIFS 误判为已格式化 → bad node type。修复为完全未映射空卷（只留 free PEB，无 VID header），
首次冷启由 UBIFS 自动格式化。单元测试验证 vol3 映射 LEB=0、无 vol_id=3 VID header。

## 三、gpon-watch 实测快照（修复后冷启）

- 版本：v0.4.1-phase1.8-cb5
- TX kill-switch：overall LOCKED（killswitch_verify=1，TX_DISABLED=YES）
- FUSE1 FORCE_LBE=0x0d / FUSE2 TEN=0x0 / FUSE3 GEARBOX_0=0x00010303 / FUSE4 EARLY_TXEN=0x07181803
- FUSE5a MISCAC2=0x0 / FUSE5b MISC_2=0x0286 / EXTRA MISC_3=0x0（LASER_OE=0）
- 光模块：Temp=30C、Vcc=3.261V、TX_Bias=0.000 mA、RX_Power=0.0uW（无下行光，符合 O1）
- SerDes：PLL_LOCK=0、CAL_STATUS=0、CDR_INTEG=0（无光时未锁，符合预期）
- GTC：state O1-Initial、RCVR_STATUS=0x00000001、LOF=1 LCDG=0 FEC=0

## 四、eth0 连通性实证结论

设备侧：
- ip link show eth0：UP,LOWER_UP，master br-lan，MAC c4:a1:51:0f:16:d2（原厂 MAC）
- ip addr show br-lan：192.168.1.1/24 UP
- brctl show：br-lan 含 eth0 + phy1-ap0（forwarding state）
- dmesg：eth0 opened v1.0.9-cb5、br-lan port 1(eth0) entered forwarding state
- 但：XRDP v0.14 PROBE: no UNIMAC port moved GTPKT on either frame (p0 stuck at 00000000)

Windows 侧（本轮 COM3 + 本机网络实证）：
- 192.168.1.2 绑在 Realtek PCIe GbE 物理网卡（MAC 10:7C:61:62:2B:2D，即 RX 帧 src）
- routecheck：不绑定/显式绑定 192.168.1.2 连接 192.168.1.1:22 均选源 192.168.1.2（走物理口）
- 但 ping -n 3 192.168.1.1：3/3 超时（transmit failed）、HTTP 超时、SSH22=False
- 光猫侧 eth0 RX=0/TX=21，GTPKT probe p0 stuck at 00000000

结论：冷启 eth0 链路层（MAC/bridge/IP）配置正确且 UP，但数据面收包未通
（GTPKT probe p0 stuck + Windows 侧无 ARP 响应）。这是 cb5 v1.0.9-cb5 驱动的数据面问题，
非 overlay 修复引入；按用户指示本轮不盲改驱动/不重编译。PC→光猫物理路径已核为
192.168.1.2 物理口，非虚拟网卡错绑。

## 五、红线遵守

- 未碰 mtd0/mtd2/mtd3/mtd4；Boot image 保持 0
- 未解锁 TX（gpon-watch 实测 LOCKED、TX_Bias=0）
- 未改 Windows 网卡 IP、未用 wincu、未 git gc
- 零重刷（overlay 修复仅 ubiupdatevol -t + 冷启）

## 六、M5 一趟验收就绪度

- gpon-watch 光功率/SerDes/GTC 判据工具就绪（本轮实测正常）
- eth0 数据面未通 → 光纤房现场若依赖网线 SSH，需先解决 PC 侧链路或 eth0 数据面
- 建议：一趟验收前在书房确认 PC 物理网卡与光猫 LAN 口的网线连通（当前 Windows 侧链路异常）

