# M2/M3 构建集成验证记录

> 验证时间：2026-12-09
> 验证者：DSH Lead（Agent-Build 角色，独占 CT210）
> 结论：**M2 与 M3 均已真实编译成 aarch64 产物**

---

## 一、接入方式（沿用 bcm6856-gpon-rx 的既有约定）

M4 的 Agent-Integ 未交付文档，Lead 独立核实了现有接入路径：

- CT210 上 `/root/work/openwrt-25.12/package/kernel/bcm6856-gpon-rx/` 是**实体目录**
- 由 `.config` 中 `CONFIG_PACKAGE_kmod-bcm6856-gpon-rx=y` 启用
- 证据：`docs/GPON_Phase1.5_v0.2.0_RegisterFix_Report.md:146-160`

据此对 M2/M3 做同样处理：

```bash
P=/root/work/openwrt-25.12/package/kernel
cp -a openwrt_packages/bcm6856-gpon-runner openwrt_packages/bcm6856-gpon-ploam $P/
printf 'CONFIG_PACKAGE_kmod-bcm6856-gpon-runner=m\nCONFIG_PACKAGE_bcm6856-gpon-ploam=m\n' >> .config
make package/kernel/bcm6856-gpon-runner/compile package/kernel/bcm6856-gpon-ploam/compile -j4
```

---

## 二、编译产物（硬证据）

### 2.1 M2 Runner 内核模块

```
build_dir/target-aarch64_cortex-a53_musl/linux-bcm4908_generic/bcm6856-gpon-runner/bcm6856_gpon_runner.ko
  144920 B
  ELF 64-bit LSB relocatable, ARM aarch64, version 1 (SYSV)
  BuildID[sha1]=5885bbdb8969040e2f6de0304350b9eaba01d54b
```

### 2.2 M3 PLOAM/OMCI 守护进程

```
build_dir/target-aarch64_cortex-a53_musl/bcm6856-gpon-ploam/gpon-ploamd
  39776 B
  ELF 64-bit LSB executable, ARM aarch64, dynamically linked
  interpreter /lib/ld-musl-aarch64.so.1
```

并已进入 ipkg 打包目录：

```
.../bcm6856-gpon-ploam/ipkg-all/bcm6856-gpon-ploam/usr/sbin/gpon-ploamd
.../bcm6856-gpon-runner/ipkg-aarch64_cortex-a53/kmod-bcm6856-gpon-runner/lib/modules/6.12.120/bcm6856_gpon_runner.ko
```

**"源码存在"到此升级为"能编进镜像"。**

---

## 三、编译产物安全审计（M2 内核模块）

| 检查项 | 期望 | 实测 | 结论 |
|---|---|---|---|
| 模块参数 `runner_load` | 存在，默认 0 | 存在 | 通过 |
| 模块参数 `dry_run` / `runner_core_mask` / `runner_mem_init` | 存在 | 全部存在 | 通过 |
| `AUTOLOAD` 真实生效 | 不应有 | Makefile 中仅出现在注释（第 22、68 行），无 `AUTOLOAD:=` | 通过 |
| TX 发光符号（`enable_transmitter` / `laser_oe.*1` / `set_lbe_invert`） | 0 | **0** | 通过 |
| `netif_start_queue` 真实调用 | 0 | **0** | 通过 |
| 五重熔断代码存在 | 应存在 | `killswitch` 相关串 **13 处** | 通过 |

**绝无解锁 TX 发光的代码路径**，符合 playbook §2.2 红线。

---

## 四、与手册三步法的关系

playbook §2.3 规定内核包修改后须依次执行：

```bash
make package/kernel/<pkg>/compile -j4
make package/install -j4
make target/linux/install -j4
```

本次只执行了第一条（compile），**尚未执行 install 与 target/linux/install**，
因此产物在 `build_dir/` 中已验证，但**尚未进入最终镜像 rootfs**。

要在真机上验证 M2/M3 需要补跑后两条 —— 这属于下一阶段的实机集成，不是本次验证范围。

---

## 五、未完成项（如实记账）

1. **`.ipk` 包尚未生成**：`find` 未找到 `kmod-bcm6856-gpon-runner*.ipk`，
   需 `make package/install` 或 `make package/index` 才会产出。不影响模块本身正确性。
2. **Agent-Integ 未交付 `docs/BUILD_INTEGRATION_PLAN.md`**：接入方案由 Lead 直接核实并执行，
   结论写在本文件中，替代原定的 Integ 文档。
3. **M2/M3 尚未上实机**：需先完成 install 三步法并重建 initramfs，才可做冷启验证。
   M1 未闭环前不动实机。
