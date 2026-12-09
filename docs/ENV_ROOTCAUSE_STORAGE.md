# 环境根因确定：`/mnt/data` 存储层无响应

> 时间：2026-12-09
> 方法：PVE REST API 查任务历史
> 结论：**不是 CT210 内核死锁，是 PVE 的 `data` 存储挂死**

---

## 一、决定性证据：PVE 任务失败原因

```
vzstop    can't lock file '/run/lock/lxc/pve-config-210.lock' - got timeout   210
vzstart   OK                                                                  210
qmreboot  VM quit/powerdown failed - got timeout 900                          900
resize    command '/usr/bin/qemu-img resize '--preallocation=metadata'       900
          -f qcow2 /mnt/data/images/900/vm-900-disk-0.qcow2
          21474836480' failed: got timeout 900
```

**三条不同的操作，全部 timeout。共同点：都要访问 `/mnt/data`。**

---

## 二、这修正了上一轮的判断

| 上一轮结论 | 本轮修正 |
|---|---|
| CT210 内核死锁拖垮 PVE | **PVE 的 `data` 存储挂死，导致 CT210 无法被正常操作** |

因果方向反了。正确链条：

```
/mnt/data 存储无响应（I/O hang）
        ↓
PVE 的 lxc/qemu 操作全部阻塞在 I/O 上（D 状态）
        ↓
loadavg 升到 33 而 CPU 0%（全是等待，不是计算）
        ↓
CT210 的 rootfs 在 data:210/vm-210-disk-0.raw → 容器读写卡死
        ↓
容器内 sshd 无法调度 → TCP 22 能连但不发 banner
        ↓
pvestatd 采集不到任何 guest 状态 → 全部 unknown
```

---

## 三、CT210 的存储位置

```
GET /nodes/pve/lxc/210/config
  rootfs : data:210/vm-210-disk-0.raw,size=60G
  memory : 8192
  cores  : 8
  onboot : 1
```

**`rootfs` 就在 `data` 上。** 所以 `data` 一挂，CT210 必然跟着挂。

---

## 四、为什么是 `data` 挂了（推断）

最后的操作序列：

1. v1.0.15 的 `make target/linux/compile -j4` 运行中
2. 期间网络中断（我这边观察到的现象）
3. 构建继续在 CT210 内跑，持续大量写 `build_dir/`（内核源码树，数 GB）
4. **`resize` 任务也在同一时期**（给 VM 900 扩容 20GB）
5. 两者叠加，`/mnt/data` 的 I/O 队列被打满或底层设备卡死

**`resize` 那条任务是重要线索**：它在扩容 `vm-900-disk-0.qcow2` 到 20GB，
`qemu-img resize --preallocation=metadata` 本身是重 I/O 操作。

如果 `data` 是单盘（非 RAID），大量并发写 + resize 很可能把设备逼到 I/O 超时。

---

## 五、恢复路径（按可行性）

### 5.1 先确认 `data` 是真的挂死还是慢

需要在 PVE 宿主上执行（我当前 SSH 打不开）：

```bash
# 1) 看存储挂载点是否还能读
ls /mnt/data/             # 如果 hang，说明设备层面卡死

# 2) 看 D 状态进程
ps -eo pid,stat,wchan:32,cmd | awk '$2 ~ /D/' | head -20

# 3) 看内核 I/O 错误
dmesg -T | tail -50 | grep -iE 'error|timeout|reset|ata|nvme|scsi'

# 4) 看负载来源
top -bn1 | head -20
```

### 5.2 若 `data` 是网络存储（NFS/iSCSI）

```bash
# 强制卸载（会失败但留下日志）
umount -f /mnt/data
# 或重启网络存储服务
systemctl restart iscsid 2>/dev/null || systemctl restart nfs-client.target
```

### 5.3 若 `data` 是本地盘且已 I/O 挂死

**只能重启 PVE 宿主。** 这是唯一能清除 D 状态进程的办法（D 状态无法 kill -9）。

```
# 宿主上执行
reboot -f
# 或
echo b > /proc/sysrq-trigger
```

### 5.4 恢复后立即做的事

```bash
# 1) 确认 CT210 能起
pct status 210
pct start 210        # 若未自动起

# 2) 确认存储健康
pvesm status

# 3) 进 CT210 检查构建残留
pct exec 210 -- df -h
pct exec 210 -- du -sh /root/work/openwrt-25.12/build_dir 2>/dev/null
```

---

## 六、对 M1 的影响

**v1.0.15 仍未编译。**

源码、补丁、扫描探针全部已入库。环境恢复后一条命令即可继续：

```bash
cd /root/work/openwrt-25.12
rm -f build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120/.prepared_*
make -j4 > /tmp/f115.log 2>&1
grep -c 'ERROR:' /tmp/f115.log
```

---

## 七、教训

1. **任务失败原因比状态字段信息量大得多。** `status=unknown` 只说明采集不到，
   `can't lock file ... got timeout` 直接指出是哪个资源卡住。
2. **因果方向容易搞反。** 上一轮我看 loadavg 高 + CT210 无响应，就判「CT210 拖垮 PVE」，
   实际是「PVE 存储挂了，CT210 只是受害者」。
3. **同期的其它任务也是证据。** `resize vm-900` 的 timeout 与 CT210 无关，
   但两者同时超时，指向共同的底层资源。
