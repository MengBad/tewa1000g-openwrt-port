#!/usr/bin/env bash
# =============================================================================
# sysupgrade_slot.sh -- TEWA-1000G OpenWrt 双槽 sysupgrade 安全封装
# =============================================================================
# 为什么需要这层封装：
#   OpenWrt 原生 sysupgrade 会自己挑一个「非活跃槽」写入，但它的选择依据是
#   platform.sh 的 platform_expected_image()/platform_identify()，本机型
#   （tianyi,tewa-1000g）走的是 ubi-full 路径（见 FLASH_GUIDE.md 附录 B）。
#   社区用户直接敲 sysupgrade 有三类风险：
#     1. 误把 initramfs.bin 当 sysupgrade 镜像传进去
#     2. 在 B 槽上运行时不知道 sysupgrade 会写 A 槽（原厂槽）—— 这会毁掉回退底座
#     3. 镜像 sha256 与 MANIFEST 不符
#   本脚本在调用 sysupgrade 之前把这三件事全部挡掉。
#
# 双槽语义（本板）：
#   运行在 mtd1(rootfs_update / OpenWrt) -> sysupgrade 写 mtd2(rootfs / 原厂)
#        => 危险！会覆盖回退底座。默认拒绝，必须 --allow-stock-overwrite 才放行。
#   运行在 mtd2(rootfs / 原厂)          -> sysupgrade 写 mtd1(rootfs_update)
#        => 正常路径，回退底座保持完好。
#
# 用法：
#   ./sysupgrade_slot.sh --image /tmp/x.ubi.bin --expect-sha256 <hash>          # 干跑
#   ./sysupgrade_slot.sh --image /tmp/x.ubi.bin --expect-sha256 <hash> --yes-i-understand
# =============================================================================

set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=./lib_gate.sh
. "${SELF_DIR}/lib_gate.sh"

GATE_LOG_PREFIX="sysupgrade"

IMAGE=""
EXPECT_SHA=""
ALLOW_STOCK_OVERWRITE=0
KEEP_CONFIG=1

usage() {
  cat <<'USAGE'
sysupgrade_slot.sh -- 双槽 sysupgrade 安全封装

用法:
  ./sysupgrade_slot.sh --image <path> [--expect-sha256 <hash>] [选项]

参数:
  --image <path>            要升级的 UBI 镜像（*-cfe.ubi.bin / *-squashfs.ubi.bin）
  --expect-sha256 <hash>    MANIFEST.txt / sha256sums 里的期望值
  --no-keep-config          等价于 sysupgrade -n（丢弃 rootfs_data 里的配置）
  --allow-stock-overwrite   允许在 B 槽运行时把 OpenWrt 写进原厂 A 槽（危险）
  --dry-run                 干跑（默认）。只打印将执行的 sysupgrade 命令。
  --yes-i-understand        显式授权真实升级。
  -h, --help                显示帮助

双槽规则:
  运行在 mtd2(原厂)  -> 写 mtd1(rootfs_update)，回退底座完好      正常
  运行在 mtd1(OpenWrt)-> 写 mtd2(rootfs 原厂)，回退底座被覆盖      默认拒绝

拒绝的镜像类型:
  * initramfs.bin（纯 RAM 镜像，没有 UBI# 头）
  * 任何头 4 字节不是 UBI# (55424923) 的文件
USAGE
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --image)                  IMAGE="${2:-}"; shift 2 ;;
    --expect-sha256)          EXPECT_SHA="${2:-}"; shift 2 ;;
    --no-keep-config)         KEEP_CONFIG=0; shift ;;
    --allow-stock-overwrite)  ALLOW_STOCK_OVERWRITE=1; shift ;;
    --dry-run)                gate_set_dry_run; shift ;;
    --yes-i-understand)       gate_set_confirm; shift ;;
    -h|--help)                usage; exit 0 ;;
    *)                        gate_die "未知参数：$1（用 --help 查看用法）" ;;
  esac
done

[ -n "${IMAGE}" ] || gate_die "缺少 --image <镜像路径>"

gate_assert_no_mode_conflict
gate_banner "M4 双槽 sysupgrade sysupgrade_slot.sh v$(gate_lib_version)"

# ---------------------------------------------------------------------------
# 1. 必须在设备上、必须有 root
# ---------------------------------------------------------------------------
gate_require_root
gate_require_proc_mtd

# ---------------------------------------------------------------------------
# 2. 镜像体检：拒绝 initramfs / 非 UBI
# ---------------------------------------------------------------------------
[ -f "${IMAGE}" ] || gate_die "镜像不存在：${IMAGE}"
IMG_BYTES="$(gate_bytes_of "${IMAGE}")"
[ "${IMG_BYTES}" -gt 0 ] || gate_die "镜像大小为 0"

case "${IMAGE}" in
  *initramfs*)
    gate_die "拒绝：${IMAGE} 看起来是 initramfs 纯 RAM 镜像。sysupgrade 只能吃 *-cfe.ubi.bin / *-squashfs.ubi.bin。"
    ;;
esac

MAGIC="$(gate_read_magic "${IMAGE}")"
[ "${MAGIC}" = "55424923" ] ||   gate_die "拒绝：镜像头是 ${MAGIC}，不是 UBI# (55424923)。sysupgrade 只接受 UBI 容器。"
gate_ok "镜像类型检查通过（UBI# 容器，${IMG_BYTES} B = $(gate_human "${IMG_BYTES}")）"

if [ "${IMG_BYTES}" -gt "$(( 0x03d00000 ))" ]; then
  gate_die "镜像 ${IMG_BYTES} B 超过 61 MiB 槽位"
fi

# ---------------------------------------------------------------------------
# 3. sha256
# ---------------------------------------------------------------------------
DEV_SHA="$(gate_sha256 "${IMAGE}")"
gate_log "sha256 : ${DEV_SHA}"
if [ -n "${EXPECT_SHA}" ]; then
  EXPECT_LOWER="$(printf '%s' "${EXPECT_SHA}" | tr 'A-F' 'a-f')"
  [ "${DEV_SHA}" = "${EXPECT_LOWER}" ] ||     gate_die "sha256 不符：实际 ${DEV_SHA} 期望 ${EXPECT_LOWER}"
  gate_ok "sha256 与 MANIFEST 期望值一致"
else
  if [ "${GATE_DRY_RUN}" = "0" ]; then
    gate_die "真实升级必须提供 --expect-sha256"
  fi
  gate_warn "干跑：未提供 --expect-sha256"
fi

# ---------------------------------------------------------------------------
# 4. 双槽目标判定
# ---------------------------------------------------------------------------
ACTIVE="$(gate_active_slot)"
gate_log "当前运行槽：${ACTIVE}"

case "${ACTIVE}" in
  stock)
    TARGET_SLOT="mtd1 rootfs_update（B 槽）"
    gate_ok "sysupgrade 将写入 ${TARGET_SLOT}，原厂 mtd2 回退底座保持完好"
    ;;
  update)
    TARGET_SLOT="mtd2 rootfs（原厂 A 槽）"
    gate_warn "当前在 OpenWrt B 槽运行，sysupgrade 会写 ${TARGET_SLOT}，覆盖原厂回退底座"
    if [ "${ALLOW_STOCK_OVERWRITE}" != "1" ]; then
      gate_die "拒绝覆盖原厂槽。若确实要升级且已备份原厂镜像，追加 --allow-stock-overwrite"
    fi
    gate_warn "已收到 --allow-stock-overwrite，继续（原厂槽将被覆盖）"
    ;;
  *)
    gate_warn "无法判定当前运行槽，sysupgrade 的实际目标槽不确定"
    if [ "${GATE_DRY_RUN}" = "0" ]; then
      gate_die "真实升级前必须能判定当前运行槽"
    fi
    TARGET_SLOT="unknown"
    ;;
esac

# ---------------------------------------------------------------------------
# 5. sysupgrade 命令组装
# ---------------------------------------------------------------------------
SU_ARGS="-v"
if [ "${KEEP_CONFIG}" = "0" ]; then
  SU_ARGS="-n -v"
fi

SU_CMD="sysupgrade ${SU_ARGS} ${IMAGE}"

if ! command -v sysupgrade >/dev/null 2>&1; then
  if [ "${GATE_DRY_RUN}" = "0" ]; then
    gate_die "找不到 sysupgrade（本固件应自带）"
  fi
  gate_warn "干跑：当前环境没有 sysupgrade，仅演示命令组装"
fi

gate_log "------------------------------------------------------------"
gate_log "sysupgrade 计划："
gate_log "  当前运行槽 : ${ACTIVE}"
gate_log "  目标槽     : ${TARGET_SLOT}"
gate_log "  保留配置   : $( [ "${KEEP_CONFIG}" = "1" ] && echo '是（-v）' || echo '否（-n，丢弃 rootfs_data）' )"
gate_log "  命令       : ${SU_CMD}"
gate_log "------------------------------------------------------------"

if [ "${GATE_DRY_RUN}" = "1" ]; then
  gate_log "[dry-run] 将执行: ${SU_CMD}"
  gate_log "============================================================"
  gate_ok "干跑结束：未调用 sysupgrade，未写任何 Flash"
  gate_log "确认无误后追加 --yes-i-understand 真实升级"
  gate_log "============================================================"
  exit 0
fi

# ---------------------------------------------------------------------------
# 6. 真实升级（sysupgrade 自己会重启）
# ---------------------------------------------------------------------------
gate_log "开始 sysupgrade，设备将在写入完成后自动重启"
# shellcheck disable=SC2086
gate_run sysupgrade ${SU_ARGS} "${IMAGE}"

gate_log "sysupgrade 返回：若设备没有自动重启，请手动执行 reboot"
exit 0
