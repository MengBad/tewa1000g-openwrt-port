# 统一验收报告（M1-M4 权威版）

> 生成：2026-12-10
> 来源：git log + 实测日志 + acceptance_gate 24/24 + selftest 14/14
> 证据分级：强=实机/日志/复核调用链；构建仅证可编译

---

## 一、总览

| 里程碑 | 状态 | 核心交付 | 验收硬标准 | 证据等级 |
|---|---|---|---|---|
| M1 eth0 13MB | 未闭环 | v1.0.23 只读诊断探针 | 13MB scp 通关 + mtd1 冷启 | 强（失败实测）|
| M2 Runner 微码 | 交付+编译 | 14 核加载器 + 复位门 | 编译零错 + 真机零 Oops | 强编译/弱实机 |
| M3 PLOAM/OMCI | 交付+单测 | O1-O5 + 轻量 OMCI | 166 断言全绿 | 强（单测）|
| M4 社区安装 | 交付+门检 | 双槽安装 + sysupgrade | bash -n 6/6 + 守门 | 强（门检）|

---

## 二、M1（未闭环）

最新实测（强）：v1.0.23 镜像上机，CALIB 探针证实 rdpa 是 CFE 固件不在 mainline 内核（/proc/modules 与 kallsyms 皆无），find_module("rdpa") 探针方向证伪。

根因收敛：CFE 微码世界 vs mainline 内核是两个独立世界。Runner 微码由 CFE 在 Linux 启动前加载，维护 CPU RX ring；mainline 驱动只看得到 cfe_pool 保留内存里的 ring object 副本，无法访问 CFE 内核对象。13+ 驱动侧修复全无效的根因在此。

实测数据：
- v1.0.21 RINGHDR：base=0127e368, retok 100→164, base[0..7] 恒定 0000
- v1.0.23 CALIB：rdpa module NOT FOUND x3
- 13MB scp：rc=1，Connection reset / Broken pipe
- eth0：RX 51337 / TX 56812, retok=279, ri=wi=44, ri_stall=278

关键 commit：063826b（v1.0.23 CALIB 结论）、524872b（根因收敛）

实测日志：
- docs/logs/m1_v121_ringhdr.md（RINGHDR 实测）
- docs/logs/m1_v123_calib.md（CALIB 探针）
- docs/logs/m1_v118_poll_live.md（ri=wi 恒定 11 秒）
- docs/M1_CFE_RDPA_DISCOVERY.md（跨固件世界根因）

剩余路线：A' 纯静态逆向 CFE 微码找 MMIO ring 头（红线内）；B 加载 M2 自研微码（需批准写 TX）。未获批准前不执行 B。

---

## 三、M2（交付+编译验证）

交付：14 核 Runner 微码加载器 + GEM 数据面骨架 + 复位门 + ERR_PTR 检查。
- 实现 commit：c1c6677（初版）、8a75ee1（复位门）、71325f6（ERR_PTR 修复）
- 验证 commit：c754bbe（首次真编译，戳穿旧产物）

实测（强，编译）：
- bcm6856_gpon_runner.ko 148,840 B（原 144,920 B）
- ELF 64-bit LSB aarch64, BuildID 0e33f35e
- strings 含 r2 新符号：ioremap failed / refusing to program / kill-switch verified
- 编译日志：CT210 /root/m2d.log, rc=0, 0 errors

红线内状态：未加载（加载会写 6 个 TX/激光寄存器，需批准）。dry_run 也写熔断。

证据等级：编译=强；真机加载零 Oops=未验证（因红线）。

---

## 四、M3（交付+单测）

交付：PLOAM O1-O5 状态机 + 轻量 OMCI（4/4 ME 表）+ rx_only 三重 TX 锁 + UCI/CLI。
- 实现 commit：c1c6677
- 复核 commit：0f5a33f

实测（强，单测）：
- 源码 8 文件 SHA256 本地/CT210 全一致
- 用其 Makefile 重新编译运行：RESULT: 166 passed, 0 failed, 166 total / STATUS: PASS
- GPON_TX_COMPILED_IN=0（TX 硬锁）

测试日志：CT210 package/kernel/bcm6856-gpon-ploam/tests/（make -C tests run）

---

## 五、M4（交付+门检）

交付：6 个社区安装脚本（免串口双槽 + sysupgrade + rollback）。
- 实现 commit：c1c6677
- 验证 commit：46a5397（sysupgrade 四守门）、a678d5f（switch_slot 惰性）、6857450（原厂槽完整性）

实测（强，门检）：
- 6/6 脚本 bash -n 通过
- GATE_TARGET_DEV=/dev/mtd1（仅备槽）
- GATE_BLACKLIST_DEV=/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4

---

## 六、质量闸

- acceptance_gate.py：24/24
- gate_selftest.py：14/14 变异测试全捕获
- git apply --check：补丁格式干净
- 本轮修复：门的 -- 签名块 off-by-one（误算成 hunk 行）

---

## 七、距 M5 的完备条件

M5 runbook 已完成：docs/M5_FiberRoom_Acceptance_Runbook.md
前提仍是 M1 闭环（13MB scp 通关 + mtd1 冷启）。M5 纯 RX 不写 TX，红线内。

---

## 八、红线遵守

全程：无 wincu、无 git gc、无二进制提交、未解锁 TX、push 全用 git -c http.sslBackend=openssl、未碰 mtd0/mtd2、未 ubiformat/切槽/冷启。

---

## 九、第 104 轮补充：用户指定基线核查

用户在目标第 1 步要求核查 "hrun-mxf15rab-cedbbe 的 eth0 v1.0.9 13MB 压测结果"：
- "hrun-mxf15rab-cedbbe" 在整个工作区无引用（疑似历史会话 ID / 已失效轨迹）
- v1.0.9 13MB 实测日志 docs/logs/m1_v109_scp13mb.md：结果 = "squashfs.ubi.bin.v109: Broken pipe"
- 即 v1.0.9 基线失败（retok 冻结 514），与当前 v1.0.23 结果一致：问题从未解决

这印证：从 v1.0.9 到 v1.0.23，14 个版本过去，13MB scp 始终 Broken pipe。
根因已收敛到 CFE/mainline 跨固件世界（见 §二），不是某一版驱动的局部 bug。

## 十、路线 A' 静态分析边际产出评估

本轮核查 GPON_P2_Runner_Findings.md：Runner 微码加载机制已挖透
（8 核基址表 RNR_*_ADDRS、rdp_core_to_image_map、镜像槽位映射）。
cferam.bin 无 rdpa 符号（纯微码）。CPU RX core 归属文档矛盾（core3 已证伪、
core0+0x800 是 doorbell）。

结论：静态线索要么已证伪、要么证据薄弱、要么需硬件实验确认。
路线 A' 的边际产出趋零；M1 闭环需要路线 B（需用户批准写 TX）或原厂未公开资料。
AI 侧纯静态分析已达极限，如实报告，不虚构进展。


---

## 十一、第 107-109 轮：Runner 初始化根因 + 可证伪驱动 bug

Runner 初始化根因（强）：bcmbca_xrdp_rnr_bringup() 零调用、microcode_loader.c 不在 Makefile、
INST 实测微码非我们的。fw_binary_0 从 rdpa.ko 提取并验证（bswap 与 INST expect 完全一致），
二进制未入库（红线）。

新可证伪 bug（第 109 轮，指令级）：rdp_recycle_buf_to_feed 每次归还都写
[x19+2018] shadow write_idx（76c74），而驱动完全漏写，只写了每128次的 feed[+6]。
若 Runner 用 shadow 判断新 buffer，这就是冻结根因。待 v1.0.24 补写验证（红线内驱动侧）。

状态：候选修复就绪，均需硬件写验证；未获授权前不执行。
