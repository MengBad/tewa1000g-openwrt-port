# 环境阻塞记录（2026-12-09）

> 状态：**CT210 sshd 卡死，无法访问**
> 影响：v1.0.15 编译与上机验证全部阻塞

---

## 一、现场诊断

### 1.1 CT210 主机活着，但 sshd 不响应

```
$ ping -n 4 10.0.0.221
Packets: Sent = 4, Received = 4, Lost = 0 (0% loss)
Minimum = 3ms, Maximum = 6ms, Average = 3ms        <- ICMP 正常

$ python -c "socket.connect(('10.0.0.221',22))"
TCP 22 OPEN                                        <- TCP 能连
recv(256) -> timed out                             <- 但收不到 SSH banner
```

**TCP 握手成功，SSH 协议层无响应** —— sshd 进程卡死，不是网络问题。

### 1.2 其它主机正常

```
10.0.0.99  (PVE)       ping 4/4, 0% loss   <- 正常
10.0.0.223 (智能插座)  ping 2/2, 0% loss   <- 正常
10.0.0.221 (CT210)     ICMP 正常, sshd 死
```

**排除物理层与网段问题**，只有 CT210 的 SSH 服务挂了。

### 1.3 无法通过 PVE 重启

```
10.0.0.99:2222 (PVE SSH)  OPEN，但 root@10.0.0.99: Permission denied (publickey,password)
10.0.0.99:8006 (PVE Web)  OPEN，但需要凭据
```

工作区 `vmwork/pve_ssh.py` 用的密钥 `id_ed25519_openwrt_migrate` 未授权给 PVE。

CT210 仅开放 22 端口，无其它入口（80/443/8080/111/2049 均关闭）。

---

## 二、构建状态未知

网络中断前最后一次构建是 v1.0.15 的 `make target/linux/compile`（日志 `/tmp/k115.log`）。

**无法确认**：
- 构建是否完成
- 是否有编译错误
- 产物在不在 `bin/targets/`

只能等 SSH 恢复后第一时间查证。

---

## 三、恢复后的第一步（已备好，可直接执行）

### 3.1 先验构建，不看 DONE

```bash
# 1) 日志里有没有 ERROR（DONE 不能作为判据）
grep -c 'ERROR:' /tmp/k115.log

# 2) 产物时间戳是不是本轮
ls -la bin/targets/bcm4908/generic/*tewa*initramfs*

# 3) 产物里有没有 v1.0.15
grep -c 'v1.0.15' bin/targets/bcm4908/generic/openwrt-bcm4908-generic-tianyi_tewa-1000g-initramfs.bin

# 4) 补丁在树里的版本
grep -c 'v1.0.15' target/linux/bcm4908/patches-6.12/906-bcm6856-xrdp-eth-diagnostic-driver.patch
grep -n 'define DRV_VERSION' build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120/drivers/net/ethernet/broadcom/bcm6856_xrdp_eth.c
```

四项全过才算构建成功。任一项不过就重编：

```bash
rm -f build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120/.prepared_*
make -j4 > /tmp/f115b.log 2>&1
grep -c 'ERROR:' /tmp/f115b.log     # 必须是 0
```

### 3.2 再上机，抓两个窗口

v1.0.15 的判据是二值的：

```
XRDP v1.0.15 GAP base+00: ...   (0x0127e368 起)
XRDP v1.0.15 MEM  mem+00: ...   (0x0127e4c0 起)
```

- 若 `base` 出现 `0x0400`（1024 entries）等环头特征 → 环头假设成立
- 若两窗口完全一致 → 假设死，344 字节是填充

---

## 四、需要人工介入

CT210 需要重启才能恢复 sshd。可行的方式：

1. **PVE 控制台**：`https://10.0.0.99:8006` → CT 210 → Console/Reboot
2. **PVE SSH**：给 `id_ed25519_openwrt_migrate` 授权，或用其它密钥
3. **物理**：如果 CT 在 PVE 上有自动重启策略，也可等

我不做任何猜测性操作（不刷写、不切槽、不动 mtd），等环境恢复。

---

## 五、M1 状态

**未闭环。** 六版全败（v1.0.8 / 1.0.9 / 1.0.10 / 1.0.11 / 1.0.13 / 1.0.14）。

当前假设：`base + 0x158 == mem`，环头在 `base` 处，驱动从未映射。
v1.0.15 探针已写好且源码自检通过，等编译上机。

未执行：`ubiformat /dev/mtd1`、CFE 切槽、冷启验机。
`mtd0` / `mtd2` 全程未碰。
