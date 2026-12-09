# PVE 恢复操作单（/mnt/data I/O 挂死）

> 生成时间：2026-12-09
> 依据：`docs/ENV_ROOTCAUSE_STORAGE.md` 的实测取证
> **这是给人在 PVE 宿主上照做的清单，不是自动化脚本**

---

## 一、已确认的事实

| 项 | 实测值 | 来源 |
|---|---|---|
| `data` 存储类型 | `dir`（本地目录） | `GET /storage` |
| `data` 挂载点 | `/mnt/data` | 同上 |
| `data` 是否共享 | `shared: 0`（本地，非网络） | 同上 |
| CT210 rootfs | `data:210/vm-210-disk-0.raw` | `GET /nodes/pve/lxc/210/config` |
| PVE 负载 | `33.62 / 33.37 / 30.78` | `GET /nodes/pve/status` |
| PVE CPU | **0 %** | 同上 |
| 存储探测 | `/nodes/pve/storage` **ReadTimeout** | 实测 |
| 存储配置列举 | `/storage` 立即返回 200 | 实测 |

**CPU 0% + 负载 33 = 三十多个进程在 D 状态等待 I/O，不是计算繁忙。**

**`/mnt/data` 是本地盘，I/O 挂死后 D 状态进程无法 `kill -9`，只能重启宿主。**

---

## 二、操作单（按顺序）

### 第 1 步：确认 `data` 确实挂死（只读，1 分钟）

在 PVE 宿主上执行（SSH 2222 端口，或用 noVNC 控制台）：

```bash
# 1.1 这个命令如果 hang 住不回，就是设备层卡死
timeout 10 ls /mnt/data/ ; echo "ls rc=$?"

# 1.2 看 D 状态进程（不可中断睡眠）
ps -eo pid,stat,wchan:32,cmd | awk '$2 ~ /^D/' | head -20

# 1.3 看内核 I/O 错误
dmesg -T | tail -60 | grep -iE 'error|timeout|reset|abort|ata|nvme|scsi|EXT4'

# 1.4 看负载来源
top -bn1 | head -20
```

**判读**：

- `ls` 超时 → 设备层挂死，跳到第 3 步
- `ls` 正常但很慢 → 是 I/O 拥堵，可等或减负
- `dmesg` 有 `ata`/`nvme` reset 或 `EXT4-fs error` → 磁盘问题，需检查硬件

### 第 2 步：若 `ls` 能返回（只是慢），尝试减负

```bash
# 2.1 找出最占 I/O 的进程
iotop -bo -n 3 -d 2 2>/dev/null | head -20 || echo 'iotop missing'

# 2.2 若发现 qemu-img resize 或 make 进程还在跑，杀它
ps -eo pid,etime,cmd | grep -E 'qemu-img|make -j' | grep -v grep
# 确认 PID 后：
kill -9 <PID>

# 2.3 等 1-2 分钟看负载是否下降
cat /proc/loadavg
```

**只有负载降到个位数，容器操作才可能恢复。**

### 第 3 步：重启宿主（若第 1 步确认设备挂死）

```bash
# 3.1 先尝试优雅重启（会等 90 秒超时）
systemctl reboot

# 3.2 若 5 分钟后没重启，强制重启
reboot -f

# 3.3 若 SSH 已断且控制台无响应，用物理电源
#     （或 IPMI/iLO，如果机器支持）
```

**这会中断所有 VM 和 CT。**

### 第 4 步：重启后检查（关键）

```bash
# 4.1 存储是否恢复健康
pvesm status
# 期望 data 一行显示 active

# 4.2 检查文件系统是否需要修复
dmesg -T | grep -iE 'EXT4|XFS' | tail -20
# 若有 'recovery required' 字样，需要 fsck

# 4.3 确认 CT210 状态
pct status 210

# 4.4 若未自动启动
pct start 210
```

### 第 5 步：进 CT210 检查构建残留（防再次撑爆）

```bash
pct exec 210 -- df -h
pct exec 210 -- du -sh /root/work/openwrt-25.12/build_dir 2>/dev/null
pct exec 210 -- du -sh /root/work/openwrt-25.12/dl 2>/dev/null
```

**若 `build_dir` 异常巨大或有残留 `.prepared_*` 锁文件**：

```bash
pct exec 210 -- rm -f /root/work/openwrt-25.12/build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120/.prepared_*
```

---

## 三、恢复后我可以立即接续的事

环境一旦恢复，我只需执行：

```bash
cd /root/work/openwrt-25.12
make -j4 > /tmp/f115.log 2>&1
grep -c 'ERROR:' /tmp/f115.log          # 必须 0
ls -la bin/targets/bcm4908/generic/*tewa*initramfs*   # 时间戳须本轮
grep -c 'v1.0.15' bin/targets/bcm4908/generic/*tianyi*initramfs.bin  # 须 > 0
```

然后上机读 v1.0.15 的 SCAN 输出，判断环头位置。

---

## 四、防止再次发生（建议）

| 建议 | 理由 |
|---|---|
| 构建时不要同时在 `data` 上跑 `qemu-img resize` | 两者都是重 I/O，单盘会被打爆 |
| 给 CT210 的 `build_dir` 设配额（`pct set 210 -rootfs ...` 或应用层 quota） | 内核源码树可达数 GB |
| 用 `make -j2` 替代 `-j4` 做内核编译 | playbook §2.3.2 已提到温和续编 |
| 监控 `pvesm status` 与 `loadavg` | 早发现 I/O 拥堵 |

---

## 五、我这边不会再做的事

- 不重复调用 PVE API 尝试重启（已证明控制通道卡在 I/O 上）
- 不做任何猜测性写入
- 不碰 mtd0 / mtd2
