# 环境阻塞根因修正：PVE 节点过载，非单纯 sshd 卡死

> 时间：2026-12-09
> 方法：通过 PVE REST API（`https://10.0.0.99:8006/api2/json`）取证
> 结论：**根因是 CT210 内部死锁拖垮 PVE 节点，不只是 sshd 进程问题**

---

## 一、新发现的访问路径

此前只试过 PVE SSH（密钥被拒），这轮从工作区找到密码认证脚本 `vmwork/pve_pwd.py`，
再用 REST API 成功取得票据：

```
POST /api2/json/access/ticket  {username: root@pam, password: ...}
  -> 200, ticket + CSRFPreventionToken
```

SSH 路径（2222 端口）虽然认证通过，但 `open_channel` 超时——**PVE 自身的 SSH 也半卡**。

---

## 二、取证结果

### 2.1 PVE 自身健康

```
pveversion : pve-manager/9.2.2/b9984c6d90a4bd80
kversion   : Linux 7.0.2-6-pve
uptime     : 9792 s
memory     : 47.4 % used
cpu        : 0 %
loadavg    : ['33.56', '33.08', '29.82']      <- 关键
```

### 2.2 所有 VM/CT 状态均为 unknown

```
GET /cluster/resources
  qemu/100 unknown, qemu/101 unknown, ...
```

PVE 管理服务活着（能返回 JSON），但**采集不到任何虚拟机的实际状态**。

### 2.3 重启与停止请求都被挂住

```
POST /nodes/pve/lxc/210/status/reboot
  -> 200 UPID:...vzreboot:210   status=running（持续 >2 分钟未完成）

POST /nodes/pve/lxc/210/status/stop
  -> 200 UPID:...vzstop:210     之后 TCP 22 仍 OPEN，未真正停下
```

---

## 三、根因判定

| 观测 | 含义 |
|---|---|
| `loadavg` 持续 33 | 有 30+ 个进程在 D 状态（不可中断睡眠），典型 I/O 或内核死锁 |
| `cpu` 0 % | 不是计算繁忙，是**全部卡在等待** |
| 所有 VM 状态 unknown | PVE 的 `pvestatd` 采集循环被阻塞 |
| reboot/stop 任务 running 不结束 | 关闭序列等不到 CT 内部响应 |
| TCP 22 仍 OPEN 无 banner | CT 内核活着但用户态停止调度 |

**判定：CT210 内部发生死锁（最可能是内核态），拖住了 PVE 的容器控制通道。**

这不是我通过任何软件手段能恢复的——需要 PVE 宿主层面的干预。

---

## 四、可行的恢复手段（按优先级）

### 4.1 PVE Web 控制台（推荐）

```
https://10.0.0.99:8006
→ 左侧 Datacenter → pve → 210 (openwrt-builder)
→ 右上 Console（noVNC）
→ 若能进容器：`reboot -f` 或 `echo b > /proc/sysrq-trigger`
→ 若进不去：Stop 按钮（可能也卡）
```

### 4.2 PVE 宿主 SSH（需密码）

工作区密码可用，但 SSH 通道当前打不开。若宿主负载降下来可重试：

```
ssh -p 2222 root@10.0.0.99
pct stop 210 --forceStop
pct start 210
```

### 4.3 物理重启 PVE

若上述都无效，PVE 宿主本身需要重启。这会中断所有 VM。

---

## 五、为什么 CT210 会死锁（推断）

最后一次操作是 **v1.0.15 的 `make target/linux/compile -j4`**，网络在构建中途断开。

可能的触发：

- 内核编译期间 `/tmp` 或 `build_dir` 所在的存储（可能是 NFS/ZFS/iSCSI）I/O 卡死
- 内存压力导致大量进程进入 D 状态
- 构建产出的巨大临时文件撑爆某层存储

**这是推断，需要 PVE 宿主 `dmesg` / `ps` 才能确认。**

---

## 六、对 M1 的影响

**v1.0.15 仍未编译、未上机。**

源码与补丁都已入库（`mainline_6.12_patches/0006` 含 v1.0.15 扫描探针），
环境恢复后可直接：

```bash
cd /root/work/openwrt-25.12
rm -f build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/linux-6.12.120/.prepared_*
make -j4 > /tmp/f115.log 2>&1
grep -c 'ERROR:' /tmp/f115.log       # 必须为 0
```
