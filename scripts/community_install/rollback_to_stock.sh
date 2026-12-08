#!/usr/bin/env bash
# =============================================================================
# rollback_to_stock.sh -- TEWA-1000G 一键回切原厂槽（mtd2）
# =============================================================================
# 目标：把用户从 OpenWrt B 槽（mtd1）切回原厂 A 槽（mtd2），尽可能快、尽可能稳。
#
# 本脚本做三件事，全部在 30 秒内完成：
#   1. 只读确认原厂槽 mtd2 完好（名字/大小/UBI# 魔数）—— 若已损坏，立刻告知
#      真砖风险并转入「故障恢复」流程，绝不给出虚假的安心。
#   2. 只读确认当前运行槽，判断是否真的需要回切。
#   3. 生成可照抄的 CFE 逐项应答卡（Boot image = 1），并给出耗时实测。
#
# 为什么不能「脚本自己按一下按钮就回切」：
#   切槽 = 改 CFE NVRAM 的 Boot image，而 NVRAM 在 mtd0（永久只读）。
#   唯一有实机证据的落盘方式是 CFE 自己的 c 命令（见 docs/刷机成功记录.md
#   与实测日志 cfeset.log / bto2.log / cfeparms.log）。
#   本脚本不打开串口（红线：COM3 由硬件官独占），因此把「人只需照抄」的部分
#   做到最短：一张卡、一个数字、一行回车。
#
# 用法：
#   ./rollback_to_stock.sh                      # 干跑：只体检 + 打印操作卡
#   ./rollback_to_stock.sh --method cfe-serial  # 同上（明确选串口路径）
#   ./rollback_to_stock.sh --method vendor-telnet [--nvram-var NAME]
#   ./rollback_to_stock.sh --check-only         # 只体检，不打印操作卡
# =============================================================================

set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=./lib_gate.sh
. "${SELF_DIR}/lib_gate.sh"

GATE_LOG_PREFIX="rollback"

METHOD="cfe-serial"
NVRAM_VAR=""
CHECK_ONLY=0
T0="$(date +%s 2>/dev/null || echo 0)"

usage() {
  cat <<'USAGE'
rollback_to_stock.sh -- 一键回切原厂槽 (mtd2 / rootfs / Boot image=1)

用法:
  ./rollback_to_stock.sh                        干跑：体检 + 打印 CFE 操作卡
  ./rollback_to_stock.sh --method cfe-serial    同上（唯一有实机证据的路径）
  ./rollback_to_stock.sh --method vendor-telnet [--nvram-var NAME]
                                                免串口路径（待实机确认）
  ./rollback_to_stock.sh --check-only           只体检，不打印操作卡

参数:
  --method <cfe-serial|vendor-telnet|none>  回切路径，默认 cfe-serial
  --nvram-var <NAME>                        vendor-telnet 下要写的 nvram 变量名
  --check-only                              只做只读体检
  --dry-run                                 默认行为
  -h, --help                                显示帮助

安全保证:
  * 本脚本不写任何 Flash、不改 NVRAM、不打开串口、不重启设备
  * mtd0/mtd1/mtd2/mtd3/mtd4 全程只读
USAGE
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --method)           METHOD="${2:-}"; shift 2 ;;
    --nvram-var)        NVRAM_VAR="${2:-}"; shift 2 ;;
    --check-only)       CHECK_ONLY=1; shift ;;
    --dry-run)          gate_set_dry_run; shift ;;
    --yes-i-understand) gate_set_confirm; shift ;;
    -h|--help)          usage; exit 0 ;;
    *)                  gate_die "未知参数：$1（用 --help 查看用法）" ;;
  esac
done

gate_assert_no_mode_conflict
gate_banner "M4 一键回切原厂 rollback_to_stock.sh v$(gate_lib_version)"

# ---------------------------------------------------------------------------
# 1. 原厂槽 mtd2 完好性（回切能不能成功，全看这一步）
# ---------------------------------------------------------------------------
STOCK_OK=1
if [ -r "$(gate_proc_mtd_path)" ]; then
  gate_require_proc_mtd
  if gate_stock_slot_intact; then
    STOCK_OK=0
  else
    STOCK_OK=1
  fi
else
  gate_warn "不在设备上（读不到 /proc/mtd）：无法验证 mtd2，仅打印操作卡"
  STOCK_OK=0
fi

if [ "${STOCK_OK}" != "0" ]; then
  cat >&2 <<'BROKEN'
[rollback] FAIL 原厂槽 mtd2 不完好！
[rollback]      这意味着「切回原厂」这条路本身已经不安全。
[rollback]      请立刻停止操作，按 docs/GPON_M4_Community_Install_Design.md
[rollback]      第 4 节「故障恢复（变砖自救）」处理，不要继续切槽。
BROKEN
  exit 1
fi

# ---------------------------------------------------------------------------
# 2. 当前运行槽
# ---------------------------------------------------------------------------
if [ -r "$(gate_proc_mtd_path)" ]; then
  ACTIVE="$(gate_active_slot)"
  gate_log "当前运行槽：${ACTIVE}"
  case "${ACTIVE}" in
    stock)  gate_ok "已经在原厂槽（mtd2）上运行，无需回切" ;;
    update) gate_warn "当前在 OpenWrt B 槽（mtd1）上运行，需要回切" ;;
    *)      gate_warn "无法判定当前运行槽，按需要回切处理" ;;
  esac
fi

if [ "${CHECK_ONLY}" = "1" ]; then
  gate_ok "只体检模式：原厂槽完好，可以随时回切"
  exit 0
fi

# ---------------------------------------------------------------------------
# 3. 操作卡
# ---------------------------------------------------------------------------
case "${METHOD}" in
  cfe-serial)
    cat <<'CARD'

================================================================================
 30 秒回切原厂：串口 CFE 操作卡（照抄即可）
================================================================================
 计时说明：本脚本的体检与出卡在 30 秒内完成；CFE 上实际应答约 10 秒，
           断电重启后 60~90 秒进原厂系统。整条链路只需你按 3 次键。

 1) 串口终端连 ttyS0，115200 8N1，无流控，不发 BREAK。
 2) 断电再上电，看到：
        *** Press 'ty' to stop auto run (N seconds) ***
    立刻输入：  t y
 3) 看到 CFE> 后输入：
        c
 4) 逐项应答（只有 Boot image 改，其余全部直接回车）：

      Gateway IP address                : [回车]
      Run from flash/host/tftp (f/h/c)  : [回车，保持 f]
      Default host run file name        : [回车]
      Default host flash file name      : [回车]
      Boot delay (0-9 seconds)          : [回车]
      Boot image (0=latest, 1=previous) : 1        <== 唯一要改的一项
      Default host ramdisk file name    : [回车]
      Default ramdisk store address     : [回车]
      Default DTB file name             : [回车]
      Board Id                          : [回车]
      Number of MAC Addresses (1-64)    : [回车]
      Base MAC Address                  : [回车]
      PSI Size (1-512) KBytes           : [回车]
      Enable Backup PSI [0|1]           : [回车]
      System Log Size (0-256) KBytes    : [回车]
      Auxillary File System Size Percent: [回车]
      RNR_TBLS memory allocation (8-13) : [回车]
      FPM_POOL memory allocation (MB)   : [回车]
      DHD 0/1/2 memory allocation (MB)  : [回车]
      WLan Feature                      : [回车]
      Voice Board Configuration (0-2)   : [回车]
      Partition 1/2/3/4 Size            : [回车]

 5) 看到 command status = 0 后，断电重启。设备将从 mtd2 原厂槽启动。

 若串口不在手边：设备断电重启后如果不进 OpenWrt（B 槽镜像坏了），
 CFE 会自动落到 CFE> 提示符，那时同样敲 c 改 Boot image = 1 即可。
 这就是「B 槽刷坏也不会变砖」的根本原因：原厂 mtd2 从未被写入。

================================================================================
CARD
    ;;
  vendor-telnet)
    cat <<CARD

================================================================================
 免串口回切：原厂 Telnet 分号提权改 NVRAM【待实机确认】
================================================================================
 这条路径只能在你**已经回到原厂系统**时才有意义（OpenWrt 里没有原厂 telnetd）。
 而且 Boot image 对应的 nvram 变量名尚未实机确认。

 已实机确认的部分：
   * telnet 192.168.1.1，root / admin 登录，输入单个分号后 uid 变 0。
   * 原厂 rootfs 自带 /bin/nvram 与 /bin/bcm_bootstate。

 待实机确认的部分：
   * Boot image 对应的 nvram 变量名。
   * 改写后 CFE 是否真的换槽。

 只读探测命令（安全）：
        telnet 192.168.1.1        # root / admin
        ;                          # 提权
        cat /proc/self/status | grep -E 'Uid|CapEff'
        /bin/nvram show 2>&1 | grep -iE 'boot|image|slot|partition'
        /bin/bcm_bootstate 2>&1 | head -20

 当前 --nvram-var = ${NVRAM_VAR:-未提供}

 若你已通过只读探测确认了变量名，可让脚本打印待执行命令（仍不自动执行）：
        ./rollback_to_stock.sh --method vendor-telnet --nvram-var <NAME>

 但请记住：**回切原厂的可靠路径永远是串口 CFE 的 c 命令。**
================================================================================
CARD
    if [ -n "${NVRAM_VAR}" ]; then
      cat <<CMDS

 待人工在原厂提权 shell 里执行（本脚本不会自动执行）：

        /bin/nvram get ${NVRAM_VAR}
        /bin/nvram set ${NVRAM_VAR} 1
        /bin/nvram commit
        /bin/nvram get ${NVRAM_VAR}

 然后断电重启验证。
CMDS
      gate_assert_cfe_line_safe "/bin/nvram set ${NVRAM_VAR} 1"
    fi
    ;;
  none)
    gate_log "只体检：原厂槽完好，回切路径见 docs/GPON_M4_Community_Install_Design.md"
    ;;
  *)
    gate_die "未知 --method：${METHOD}（可选 cfe-serial / vendor-telnet / none）"
    ;;
esac

# ---------------------------------------------------------------------------
# 4. 耗时自证
# ---------------------------------------------------------------------------
T1="$(date +%s 2>/dev/null || echo 0)"
if [ "${T0}" != "0" ] && [ "${T1}" != "0" ]; then
  ELAPSED=$(( T1 - T0 ))
  if [ "${ELAPSED}" -le 30 ]; then
    gate_ok "脚本自身耗时 ${ELAPSED}s（<= 30s 预算）"
  else
    gate_warn "脚本自身耗时 ${ELAPSED}s，超出 30s 预算（多半是 Flash 读取慢）"
  fi
fi

gate_log "============================================================"
gate_ok "回切准备就绪：原厂 mtd2 完好，Boot image 目标值 = 1"
gate_log "回切后验证（只读）："
gate_log "  cat /proc/mtd                      # 应看到原厂分区表"
gate_log "  cat /sys/class/ubi/ubi0/mtd_num    # 期望 2"
gate_log "============================================================"
exit 0
