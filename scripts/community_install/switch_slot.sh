#!/usr/bin/env bash
# =============================================================================
# switch_slot.sh -- TEWA-1000G 双槽「切槽」指引与安全校验
# =============================================================================
# 重要设计决定（必须如实告知用户）：
#
#   切槽 = 改 CFE NVRAM 的 Boot image 一项（0=latest, 1=previous）。
#   本项目没有任何证据证明 Linux 侧可以安全地改写这一项，因此：
#
#     * 路径 A（cfe-serial）：唯一有实机证据的切槽方式。
#       证据：docs/CFE完整信息档案.md（p 命令列出 Boot image）、
#             docs/刷机成功记录.md（c 命令改 Boot image）、
#             实测日志 cfeset.log / bto2.log / cfeparms.log（c 命令逐项应答实录）。
#       本脚本不打开任何串口（红线：COM3 由硬件官独占），
#       只打印可照抄的逐行操作卡，并校验每一行不含危险命令。
#
#     * 路径 B（vendor-telnet）：免串口路径，待实机确认。
#       已知事实：原厂固件 telnet root/admin 登录后输入 ';' 可拿到 uid=0
#       （docs/TX帧在core2SRAM_决定性发现.md 33.1）；
#       原厂 rootfs 里存在 /bin/nvram 与 /bin/bcm_bootstate
#       （stock_mtd4_pon_snapshot.txt）。
#       未知事实：Boot image 对应的 nvram 变量名、以及改写后 CFE 是否真的换槽。
#       => 本脚本只提供只读探测；写操作必须显式给出 --nvram-var 并标注未验证。
#
# 用法：
#   ./switch_slot.sh --to-update --method cfe-serial      # 打印串口操作卡
#   ./switch_slot.sh --to-update --method vendor-telnet   # 打印免串口探测卡
#   ./switch_slot.sh --to-stock  --method cfe-serial
# =============================================================================

set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=./lib_gate.sh
. "${SELF_DIR}/lib_gate.sh"

GATE_LOG_PREFIX="switch"

TARGET_SLOT=""
METHOD=""
NVRAM_VAR=""

usage() {
  cat <<'USAGE'
switch_slot.sh -- 切换 CFE 启动槽（只改 Boot image 一项）

用法:
  ./switch_slot.sh --to-update --method cfe-serial
  ./switch_slot.sh --to-stock  --method cfe-serial
  ./switch_slot.sh --to-update --method vendor-telnet [--nvram-var NAME]
  ./switch_slot.sh --to-stock  --method vendor-telnet [--nvram-var NAME]

参数:
  --to-update     切到 B 槽（mtd1 / rootfs_update），Boot image = 0
  --to-stock      切回原厂 A 槽（mtd2 / rootfs），Boot image = 1
  --method cfe-serial     串口进 CFE 敲 c（唯一有实机证据的路径）
  --method vendor-telnet  原厂 Telnet 分号提权后改 NVRAM（待实机确认）
  --nvram-var <NAME>      vendor-telnet 路径下要写的 nvram 变量名（未验证，谨慎）
  --dry-run               默认；本脚本永不直接改硬件，只打印操作卡
  --yes-i-understand      vendor-telnet 写操作需要显式授权（仍标未验证）
  -h, --help              显示帮助

槽位与 Boot image 的对应（本板实测）:
  Boot image = 0  -> 从 mtd1 rootfs_update 启动（OpenWrt）
  Boot image = 1  -> 从 mtd2 rootfs 启动（原厂固件）

红线:
  * 进 CFE 敲 c 时，只允许修改 Boot image 一项，其余提示项一律直接回车
  * 任何情况下不得使用会擦写 Flash 或改 OTP 的 CFE 命令
USAGE
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --to-update)        TARGET_SLOT="update"; shift ;;
    --to-stock)         TARGET_SLOT="stock";  shift ;;
    --method)           METHOD="${2:-}"; shift 2 ;;
    --nvram-var)        NVRAM_VAR="${2:-}"; shift 2 ;;
    --dry-run)          gate_set_dry_run; shift ;;
    --yes-i-understand) gate_set_confirm; shift ;;
    -h|--help)          usage; exit 0 ;;
    *)                  gate_die "未知参数：$1（用 --help 查看用法）" ;;
  esac
done

[ -n "${TARGET_SLOT}" ] || gate_die "必须指定 --to-update 或 --to-stock"
[ -n "${METHOD}" ]      || gate_die "必须指定 --method cfe-serial 或 --method vendor-telnet"

case "${TARGET_SLOT}" in
  update) BOOT_IMAGE_WANT="0"; SLOT_DESC="mtd1 rootfs_update（OpenWrt B 槽）" ;;
  stock)  BOOT_IMAGE_WANT="1"; SLOT_DESC="mtd2 rootfs（原厂 A 槽）"       ;;
esac

gate_assert_no_mode_conflict
gate_banner "M4 切槽 switch_slot.sh v$(gate_lib_version) -> ${SLOT_DESC}"

# ---------------------------------------------------------------------------
# 前置只读体检（任何切槽前都先确认两个槽的实际状态）
# ---------------------------------------------------------------------------
if [ -r "$(gate_proc_mtd_path)" ]; then
  gate_require_proc_mtd
  gate_resolve_target
  if gate_stock_slot_intact; then
    :
  else
    gate_warn "原厂槽 mtd2 检查未通过：切回原厂可能失败，请先看文档「故障恢复」一节"
  fi
  gate_log "当前运行槽：$(gate_active_slot)"
else
  gate_warn "不在设备上（读不到 /proc/mtd）：跳过槽位体检，仅输出操作卡"
fi

# ---------------------------------------------------------------------------
# 路径 A：串口 CFE（唯一有实机证据）
# ---------------------------------------------------------------------------
emit_cfe_card() {
  cat <<CARD

================================================================================
 路径 A：串口进 CFE 切槽（唯一有实机证据的路径）
================================================================================
 需要的硬件：USB-TTL 串口线，接主板 ttyS0，115200 8N1，3.3V 电平。

 步骤：
 1) 打开串口终端（PuTTY / minicom / screen / picocom），参数 115200 8N1，
    关闭流控（RTS/CTS = None）。不要发送 BREAK。

 2) 给光猫断电再上电，在串口里盯着这一行：
        *** Press 'ty' to stop auto run (N seconds) ***
    在这 N 秒内连续输入两个字符：  t y
    看到  CFE>  提示符即成功打断自动启动。

 3) 在 CFE> 下输入单字符命令：
        c
    它会逐项询问启动参数。只改 Boot image 这一项，其余全部直接回车。

    逐项应答卡（按提示顺序）：

      Gateway IP address                : [直接回车，保持原值]
      Run from flash/host/tftp (f/h/c)  : [直接回车，保持 f]
      Default host run file name        : [直接回车，保持原值]
      Default host flash file name      : [直接回车，保持原值]
      Boot delay (0-9 seconds)          : [直接回车，保持原值]
      Boot image (0=latest, 1=previous) : ${BOOT_IMAGE_WANT}      <== 只改这一行
      Default host ramdisk file name    : [直接回车，保持原值]
      Default ramdisk store address     : [直接回车，保持原值]
      Default DTB file name             : [直接回车，保持原值]
      Board Id                          : [直接回车，保持原值]
      Number of MAC Addresses (1-64)    : [直接回车，保持原值]
      Base MAC Address                  : [直接回车，保持原值]
      PSI Size (1-512) KBytes           : [直接回车，保持原值]
      Enable Backup PSI [0|1]           : [直接回车，保持原值]
      System Log Size (0-256) KBytes    : [直接回车，保持原值]
      Auxillary File System Size Percent: [直接回车，保持原值]
      RNR_TBLS memory allocation (8-13) : [直接回车，保持原值]
      FPM_POOL memory allocation (MB)   : [直接回车，保持原值]
      DHD 0/1/2 memory allocation (MB)  : [直接回车，保持原值]
      WLan Feature                      : [直接回车，保持原值]
      Voice Board Configuration (0-2)   : [直接回车，保持原值]
      Partition 1/2/3/4 Size            : [直接回车，保持原值]

 4) 回车到底后，CFE 会打印 command status = 0 并回到 CFE>。

 5) 用 p 命令核对（只读）：
        p
    确认 Boot image (0=latest, 1=previous) : ${BOOT_IMAGE_WANT}

 6) 断电重启（或用智能插座 cycle），观察是否从 ${SLOT_DESC} 启动。

 关键坑（本项目实测）：
   * CFE 交互式 c 命令的行结束符是单个 CR，不是 CRLF。
     用自动化脚本发 CRLF 会导致每次应答错位一格（Host IP 被填进 Gateway）。
     手工敲键盘不受影响。
   * 若 Boot image 应答没有生效，按 cfeset.log 的现象重新从第 3 步再来一次。

================================================================================
CARD
}

# ---------------------------------------------------------------------------
# 路径 B：原厂 Telnet 分号提权（待实机确认）
# ---------------------------------------------------------------------------
emit_telnet_card() {
  cat <<CARD

================================================================================
 路径 B：免串口 —— 原厂 Telnet 分号提权后改 NVRAM【待实机确认】
================================================================================
 证据等级说明（必须读完再动手）：
   已实机确认：原厂固件 telnet 用 root / admin 登录，输入单个分号后
      shell 报 syntax error，但权限上下文不回退，后续命令以 uid=0 执行
      （Uid 100 -> 0，CapEff -> 0000003fffffffff）。
      来源：docs/TX帧在core2SRAM_决定性发现.md 33.1
   已实机确认：原厂 rootfs 里存在 /bin/nvram 与 /bin/bcm_bootstate
      （stock_mtd4_pon_snapshot.txt）。
   待实机确认：Boot image 对应的 nvram 变量名。
   待实机确认：用 /bin/nvram 改写后，CFE 下次启动是否真的换槽。
   待实机确认：/bin/bcm_bootstate 的参数与语义。

 结论：本路径目前只能做只读探测。真正的切槽仍必须走路径 A（串口）。
       除非你愿意当第一个验证者，并接受「切了但没换槽」的结果。

 第一步：只读探测（安全，不改任何东西）
   在电脑上：
        telnet 192.168.1.1
   登录：
        Login: root
        Password: admin
   提权（输入一个分号再回车）：
        ;
   确认权限（应看到 Uid: 0 0 0 0）：
        cat /proc/self/status | grep -E 'Uid|CapEff'

 第二步：列出所有 nvram 键，找出与启动槽相关的项（只读）
        /bin/nvram show 2>&1 | grep -iE 'boot|image|slot|partition'

 第三步：读 /bin/bcm_bootstate 的用法（只读）
        /bin/bcm_bootstate 2>&1 | head -20
        /bin/bcm_bootstate --help 2>&1 | head -20

 第四步：把第二步/第三步的输出贴到项目 issue，实机确认变量名后再谈写。

 ------------------------------------------------------------------------------
 如果你坚持现在就试写（未验证，风险自负）：
   必须同时给出 --nvram-var，且脚本会打印待执行命令而不是自动执行。
   当前 --nvram-var = ${NVRAM_VAR:-未提供}
 ------------------------------------------------------------------------------
CARD

  if [ -n "${NVRAM_VAR}" ]; then
    gate_warn "vendor-telnet 写操作：变量名 '${NVRAM_VAR}' 未经验证"
    if [ "${GATE_CONFIRM}" != "1" ]; then
      gate_log "未加 --yes-i-understand：仅打印命令，不提供执行路径"
    fi
    cat <<CMDS

 待人工在提权后的原厂 shell 里逐条执行的命令（本脚本不会自动执行）：

        /bin/nvram get ${NVRAM_VAR}
        /bin/nvram set ${NVRAM_VAR} ${BOOT_IMAGE_WANT}
        /bin/nvram commit
        /bin/nvram get ${NVRAM_VAR}

 执行完必须断电重启验证。若重启后仍从原槽启动，说明变量名或机制不对，
 立即改用路径 A（串口 CFE）。
CMDS
    gate_assert_cfe_line_safe "/bin/nvram get ${NVRAM_VAR}"
  else
    gate_log "未提供 --nvram-var：只输出只读探测卡"
  fi
}

# ---------------------------------------------------------------------------
# 路径 C：不做任何事的说明卡
# ---------------------------------------------------------------------------
emit_noop_card() {
  cat <<CARD

================================================================================
 本脚本不会自动改硬件
================================================================================
 原因：切槽要改 CFE NVRAM，而 NVRAM 在 mtd0（nvram 分区）里，
       那是本项目永久只读的分区。任何绕过 CFE 直接写 mtd0 的做法
       都可能把设备变成真砖（丢 MAC 与无线校准）。
 所以切槽只能通过 CFE 自己的 c 命令（由 CFE 负责安全落盘）。

 请选一条路径重新运行：
   ./switch_slot.sh --to-${TARGET_SLOT} --method cfe-serial
   ./switch_slot.sh --to-${TARGET_SLOT} --method vendor-telnet
================================================================================
CARD
}

case "${METHOD}" in
  cfe-serial)
    emit_cfe_card
    gate_log "操作卡已输出：Boot image -> ${BOOT_IMAGE_WANT}（${SLOT_DESC}）"
    ;;
  vendor-telnet)
    emit_telnet_card
    gate_log "免串口路径：仅只读探测，写操作待实机确认"
    ;;
  none)
    emit_noop_card
    ;;
  *)
    gate_die "未知 --method：${METHOD}（可选 cfe-serial / vendor-telnet / none）"
    ;;
esac

gate_log "============================================================"
gate_log "切槽完成后请运行只读验证："
gate_log "  ./preflight_check.sh --image <镜像>   # 确认槽位状态"
gate_log "  cat /proc/cmdline; cat /sys/class/ubi/ubi0/mtd_num"
gate_log "回切原厂（30 秒内）：./rollback_to_stock.sh"
gate_log "============================================================"
exit 0
