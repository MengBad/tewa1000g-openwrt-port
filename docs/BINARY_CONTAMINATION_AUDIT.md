# 仓库二进制污染审计

> 审计时间：2026-12-09
> 触发：例行仓库完整性核查时发现
> 严重性：违反 playbook §2.3.3 硬红线（严禁将任何二进制提交到 Git）

---

## 一、事实

```
$ git ls-files | grep -icE '\.(bin|ko|apk|dtb|o|elf|img|ubi)$'
127
```

**127 个二进制文件被 Git 跟踪。**

仓库总计 651 个跟踪文件，二进制占 19.5%。

---

## 二、分布

| 目录 | 数量 | 内容 | 引入 commit |
|---|---|---|---|
| uboot/net_port/ | 46 | u-boot 变体 bin、fw_binary_*.bin、fw_predict_*.bin、.o 目标文件 | 早期 |
| openwrt/kmods-4.1.51/prebuilt/ | 33 | 预编译内核模块 | 早期 |
| modules/ | 36 | 原厂驱动 .ko（rdpa、gponstack、wl、bdmf 等） | e21b89b |
| firmware_backup/ | 10 | 8 个分区完整备份（383 MB） | 04657f8 |
| uboot/u-boot-0x80000000.bin | 1 | U-Boot 镜像 | 早期 |
| lab/esp32_bridge_v3/*.bin | 1 | ESP32 合并固件 | 早期 |

---

## 三、违反了哪条

docs/DSH_MASTER_PLAYBOOK.md §2.3.3：

> 严禁将任何闭源/二进制/凭据提交到 Git：.bin、.ko、.apk、.dtb、.manifest、
> .secrets、.mijia_plug.json 一律不得入库；仅提交纯开源源码、补丁、脚本、文档、
> MANIFEST.txt、sha256sums。

.gitignore 里确实写了 *.bin、*.ko、*.dtb、*.o，
但这些文件是在 .gitignore 生效之前就提交的 ——
**gitignore 只对未跟踪的新文件生效，不会移除已跟踪的**。

---

## 四、为什么我没有立即删除

三个理由：

1. **这些可能是唯一备份。** firmware_backup/ 里是原厂 8 个分区的完整镜像，
   包括 mtd2 原厂主槽（回退底座）。删掉后若本地也丢失，无法恢复。
2. **modules/*.ko 是逆向分析基础样本。** rdpa.ko 是本次 M1 破译 ri/wi、+0x0C、
   feed ring 的全部依据（md5 17d07cb5d3564c5fd0c78f58e4711690）。
3. **改写历史需要 git filter-repo 并强推**，不可逆；playbook 明确禁止 git gc，
   强推风险更高。

**在用户未明确批准前，不做任何破坏性操作。**

---

## 五、可选处置方案（需用户决定）

### 方案 A：维持现状 + 记录豁免

- README 显式声明「本仓库含历史二进制资产，因备份不可再生而保留」
- 新增文件严格走 .gitignore
- 代价：仓库体积大，与 playbook 条文冲突

### 方案 B：移出当前树，保留历史（推荐）

```bash
git rm --cached -r firmware_backup/ modules/ openwrt/kmods-4.1.51/prebuilt/
git rm --cached uboot/net_port/fw/*.bin uboot/net_port/*.bin uboot/net_port/*.o
git commit -m 'chore: untrack binary assets (kept locally)'
```

- 前提：先确认本机磁盘有完整副本
- 代价：历史体积不变，但 HEAD 不再包含
- **不改变任何 commit hash，可逆**

### 方案 C：彻底改写历史（不可逆，不推荐）

```bash
git filter-repo --path firmware_backup/ --path modules/ --invert-paths
git push --force origin main
```

- 代价：所有 commit hash 改变，已推送历史被重写，
  用户其它会话的本地仓库全部失效
- 风险高于 playbook 已禁止的 git gc

---

## 六、建议

**方案 B**，理由：

- 满足「HEAD 不再新增二进制」的最低要求
- 不破坏历史，不改变 commit hash，完全可逆
- 本机保留副本，随时可取回

执行前必须先确认本地副本完整：

```bash
du -sh firmware_backup/ modules/ openwrt/kmods-4.1.51/prebuilt/ uboot/net_port/fw/
```

---

## 七、对里程碑的影响

**无影响。** 这些二进制不参与构建（构建在 CT210 用 openwrt_packages/ 源码）。

openwrt_packages/ 下 21 个文件全是纯文本，无二进制。

---

## 八、结论

| 项 | 状态 |
|---|---|
| 是否违反红线 | 是，127 个文件 |
| 是否我引入 | 否，早期提交 04657f8 / e21b89b |
| 是否影响当前构建 | 否 |
| 是否已处置 | 否，等用户决定 |
| 我是否擅自删除 | 否，不做不可逆操作 |
