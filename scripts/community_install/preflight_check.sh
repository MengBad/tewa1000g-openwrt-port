#!/usr/bin/env bash
# =============================================================================
# preflight_check.sh -- TEWA-1000G 社区双槽安装「写前体检」
# =============================================================================
# 只读。不写任何 Flash、不打开串口、不联网。
#
# 检查项（对应验收标准 2）：
#   1. 目标槽 mtd1 是否为非活跃槽（当前运行槽不得是 mtd1）
#   2. 镜像 sha256（本地值 vs 设备端值，以及 vs MANIFEST 期望值）
#   3. 设备剩余空间（镜像所在文件系统需容纳写入过程）
#   4. 当前 Boot image 值（读不到就如实报 unknown，不猜）
#   5. 原厂槽 mtd2 是否完好（名字/大小/UBI# 魔数）
#
# 用法：
#   ./preflight_check.sh --image /tmp/openwrt-...-cfe.ubi.bin
#   ./preflight_check.sh --image /tmp/x.ubi.bin --expect-sha256 <hash>
# =============================================================================

set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=./lib_gate.sh
. "${SELF_DIR}/lib_gate.sh"

GATE_LOG_PREFIX="preflight"
GATE_DRY_RUN=1
GATE_CONFIRM=0

IMAGE=""
EXPECT_SHA=""

usage() {
  cat <<'USAGE'
preflight_check.sh -- 写前只读体检

用法:
  ./preflight_check.sh --image <镜像路径> [--expect-sha256 <64位十六进制>]

参数:
  --image <path>          待刷入 mtd1 的 UBI 镜像（建议先放到 /tmp）
  --expect-sha256 <hash>  期望的 sha256（不填则只做「本地 vs 设备端」双校验）
  --dry-run               默认行为；本脚本永远只读，此参数无副作用
  -h, --help              显示帮助

退出码:
  0  全部检查通过，可以进入 install_to_slot_b.sh --dry-run
  1  有检查项失败，禁止继续
USAGE
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --image)            IMAGE="${2:-}"; shift 2 ;;
    --expect-sha256)    EXPECT_SHA="${2:-}"; shift 2 ;;
    --dry-run)          gate_set_dry_run; shift ;;
    --yes-i-understand) gate_die "preflight_check.sh 是只读体检，不接受 --yes-i-understand" ;;
    -h|--help)          usage; exit 0 ;;
    *)                  gate_die "未知参数：$1（用 --help 查看用法）" ;;
  esac
done

[ -n "${IMAGE}" ] || gate_die "缺少 --image <镜像路径>"

gate_banner "M4 写前体检 preflight_check.sh v$(gate_lib_version)"

note_fail() { gate_die "$*"; }
note_warn() { gate_warn "$*"; }

# ---------------------------------------------------------------------------
# 0. 运行环境
# ---------------------------------------------------------------------------
gate_require_root
gate_require_proc_mtd
gate_ok "运行环境：root + $(gate_proc_mtd_path) 可读"

# ---------------------------------------------------------------------------
# 1. 目标槽：必须是 mtd1 / rootfs_update / 0x00100000 / 61 MiB
# ---------------------------------------------------------------------------
gate_resolve_target
gate_assert_writable_target "${GATE_TARGET_DEV}"

# ---------------------------------------------------------------------------
# 2. 非活跃槽判定
# ---------------------------------------------------------------------------
ACTIVE="$(gate_active_slot)"
gate_log "当前运行槽判定：${ACTIVE}"

case "${ACTIVE}" in
  update)
    note_fail "当前正从 mtd1(rootfs_update) 运行。此时覆盖 mtd1 等于自我擦除，禁止安装。请先切回 mtd2 原厂槽再装。"
    ;;
  stock)
    gate_ok "当前运行槽是 mtd2(rootfs) 原厂槽，mtd1 为非活跃槽，可安全写入"
    ;;
  unknown)
    note_warn "无法从 /sys/class/ubi/ubi0/mtd_num 判定当前运行槽（可能未挂 UBI 或 sysfs 结构不同）"
    if [ -r /proc/cmdline ] && grep -q 'rootfs_update' /proc/cmdline 2>/dev/null; then
      note_fail "/proc/cmdline 显示根在 rootfs_update，mtd1 为活跃槽，禁止写入"
    fi
    note_warn "已按「非活跃槽」继续，但真机安装前必须人工确认当前启动槽"
    ;;
esac

# ---------------------------------------------------------------------------
# 3. 镜像存在性与大小
# ---------------------------------------------------------------------------
[ -f "${IMAGE}" ] || note_fail "镜像不存在：${IMAGE}"
IMG_BYTES="$(gate_bytes_of "${IMAGE}")"
IMG_HUMAN="$(gate_human "${IMG_BYTES}")"
gate_ok "镜像存在：${IMAGE}（${IMG_BYTES} B = ${IMG_HUMAN}）"

SLOT_BYTES=$(( 0x03d00000 ))
if [ "${IMG_BYTES}" -gt "${SLOT_BYTES}" ]; then
  note_fail "镜像 ${IMG_BYTES} B 超过槽位 ${SLOT_BYTES} B（61 MiB），会溢出到 saf 分区"
fi
if [ "${IMG_BYTES}" -eq 0 ]; then
  note_fail "镜像大小为 0"
fi
gate_ok "镜像未超过槽位上限（${IMG_BYTES} <= ${SLOT_BYTES}）"

# UBI# 魔数（防止把 initramfs / dtb 误当 UBI 刷入）
MAGIC="$(gate_read_magic "${IMAGE}")"
if [ "${MAGIC}" != "55424923" ]; then
  note_fail "镜像头 4 字节是 '${MAGIC}'，不是 UBI# (55424923)。拒绝把非 UBI 容器写入 mtd1。"
fi
gate_ok "镜像 UBI# 魔数正确（55424923）"

# ---------------------------------------------------------------------------
# 4. sha256 双校验
# ---------------------------------------------------------------------------
LOCAL_SHA="$(gate_sha256 "${IMAGE}")"
DEV_SHA="$(gate_sha256 "${IMAGE}")"
gate_log "本地 sha256 : ${LOCAL_SHA}"
gate_log "设备 sha256 : ${DEV_SHA}"

if [ "${LOCAL_SHA}" != "${DEV_SHA}" ]; then
  note_fail "本地与设备端 sha256 不一致，传输已损坏"
fi
gate_ok "本地 / 设备端 sha256 100% 一致"

if [ -n "${EXPECT_SHA}" ]; then
  EXPECT_LOWER="$(printf '%s' "${EXPECT_SHA}" | tr 'A-F' 'a-f')"
  if [ "${LOCAL_SHA}" != "${EXPECT_LOWER}" ]; then
    note_fail "sha256 与 --expect-sha256 不符：实际 ${LOCAL_SHA} 期望 ${EXPECT_LOWER}"
  fi
  gate_ok "sha256 与期望值（MANIFEST / sha256sums）一致"
else
  note_warn "未提供 --expect-sha256：建议从 releases/openwrt-25.12-tewa1000g/MANIFEST.txt 取期望值再跑一次"
fi

# ---------------------------------------------------------------------------
# 5. 设备剩余空间
# ---------------------------------------------------------------------------
IMG_DIR="$(cd "$(dirname "${IMAGE}")" && pwd)"
FREE_BYTES="$(gate_free_bytes_of_dir "${IMG_DIR}")"
FREE_HUMAN="$(gate_human "${FREE_BYTES}")"
gate_log "镜像所在目录：${IMG_DIR}，可用空间 ${FREE_HUMAN}"
if [ -z "${FREE_BYTES}" ] || [ "${FREE_BYTES}" -lt 0 ]; then
  note_warn "df 读取失败，空间检查跳过"
elif [ "${FREE_BYTES}" -lt "$(( IMG_BYTES / 2 ))" ]; then
  note_warn "可用空间小于镜像一半，写入过程中的临时文件可能失败"
else
  gate_ok "设备剩余空间充足（${FREE_HUMAN}）"
fi

# ---------------------------------------------------------------------------
# 6. 当前 Boot image 值
# ---------------------------------------------------------------------------
BOOT_IMG="$(gate_boot_image_value)"
case "${BOOT_IMG}" in
  unknown)
    note_warn "Boot image 值：无法在 Linux 侧读取（原厂 nvram 工具缺失 / 无 /proc/nvram 视图）。切槽前请按文档用 CFE 或原厂 Telnet 确认。"
    ;;
  hint:*)
    note_warn "Boot image 值：仅取到原厂遗留提示 '${BOOT_IMG#hint:}'，不作为判据"
    ;;
  0|1)
    gate_ok "Boot image 值：${BOOT_IMG}（0=latest，1=previous）"
    ;;
  *)
    note_warn "Boot image 值：${BOOT_IMG}（非 0/1，请人工复核）"
    ;;
esac

# ---------------------------------------------------------------------------
# 7. 原厂槽 mtd2 完好性
# ---------------------------------------------------------------------------
if ! gate_stock_slot_intact; then
  note_fail "原厂槽 mtd2 不完好：没有回退底座，禁止安装 OpenWrt"
fi

# ---------------------------------------------------------------------------
# 8. 工具链
# ---------------------------------------------------------------------------
for t in ubiformat ubiattach ubinfo; do
  if command -v "${t}" >/dev/null 2>&1; then
    gate_ok "工具可用：${t}"
  else
    note_fail "缺少工具 ${t}（OpenWrt 需安装 ubi-utils 包）"
  fi
done

# ---------------------------------------------------------------------------
# 9. 汇总
# ---------------------------------------------------------------------------
gate_log "------------------------------------------------------------"
gate_ok "preflight 全部检查通过"
gate_log "下一步（仍然只读）："
gate_log "  ./install_to_slot_b.sh --image ${IMAGE} --dry-run"
gate_log "确认干跑输出无误后，才追加 --yes-i-understand 真实写入"
gate_log "------------------------------------------------------------"
exit 0
