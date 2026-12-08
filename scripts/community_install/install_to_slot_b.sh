#!/usr/bin/env bash
# =============================================================================
# install_to_slot_b.sh -- TEWA-1000G 社区一键「写入非活跃 B 槽」
# =============================================================================
# 这个脚本只做一件事：把已校验的 UBI 镜像写进 /dev/mtd1 (rootfs_update)。
# 它不切槽、不改 NVRAM、不重启、不碰原厂槽。切槽是独立的一步（switch_slot.sh）。
#
# 硬约束（逐条对应任务书 Constraints）：
#   C1 只允许写 /dev/mtd1；mtd0/mtd2/mtd3/mtd4 是硬黑名单，命中即 exit 1
#   C2 写前双校验 sha256；写入必须 ubiformat -f <file> -y（保留坏块表）
#   C3 不出现任何危险 CFE 命令
#   C5 默认 --dry-run，必须 --yes-i-understand 才真写
#
# 用法：
#   ./install_to_slot_b.sh --image /tmp/x.ubi.bin --expect-sha256 <hash>            # 干跑
#   ./install_to_slot_b.sh --image /tmp/x.ubi.bin --expect-sha256 <hash> --yes-i-understand
# =============================================================================

set -euo pipefail

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=./lib_gate.sh
. "${SELF_DIR}/lib_gate.sh"

GATE_LOG_PREFIX="install"

IMAGE=""
LOCAL_IMAGE=""
LOCAL_SHA=""
EXPECT_SHA=""

usage() {
  cat <<'USAGE'
install_to_slot_b.sh -- 把 UBI 镜像写入非活跃 B 槽 (/dev/mtd1)

用法:
  ./install_to_slot_b.sh --image <设备上的镜像路径> [校验参数] [--dry-run|--yes-i-understand]

参数:
  --image <path>         设备上的 UBI 镜像路径（通常是 /tmp/xxx-cfe.ubi.bin）
  --local-image <path>   PC 侧同一份镜像（做真正的「本地 vs 设备端」双校验）
  --local-sha256 <hash>  PC 侧已算好的 sha256（与 --local-image 二选一）
  --expect-sha256 <hash> MANIFEST.txt / sha256sums 里的期望 sha256
  --dry-run              干跑（默认）。只打印将执行的命令，不写 Flash。
  --yes-i-understand     显式授权真实写入 mtd1。
  -h, --help             显示帮助

安全行为:
  * 目标必须是 /dev/mtd1 且分区名必须是 rootfs_update，否则 exit 1
  * /dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4 命中黑名单立即 exit 1
  * 当前若正从 mtd1 运行，直接拒绝（自我擦除）
  * 镜像头必须是 UBI# (55424923)，否则拒绝
  * 写入命令固定为: ubiformat /dev/mtd1 -f <image> -y
USAGE
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --image)            IMAGE="${2:-}"; shift 2 ;;
    --local-image)      LOCAL_IMAGE="${2:-}"; shift 2 ;;
    --local-sha256)     LOCAL_SHA="${2:-}"; shift 2 ;;
    --expect-sha256)    EXPECT_SHA="${2:-}"; shift 2 ;;
    --dry-run)          gate_set_dry_run; shift ;;
    --yes-i-understand) gate_set_confirm; shift ;;
    -h|--help)          usage; exit 0 ;;
    *)                  gate_die "未知参数：$1（用 --help 查看用法）" ;;
  esac
done

[ -n "${IMAGE}" ] || gate_die "缺少 --image <镜像路径>"

gate_assert_no_mode_conflict
gate_banner "M4 写入 B 槽 install_to_slot_b.sh v$(gate_lib_version)"

# ---------------------------------------------------------------------------
# 1. 运行环境 + 目标槽三重确认 + 黑名单
# ---------------------------------------------------------------------------
gate_require_root
gate_resolve_target
gate_assert_writable_target "${GATE_TARGET_DEV}"

# ---------------------------------------------------------------------------
# 2. 活跃槽检查：禁止自我擦除
# ---------------------------------------------------------------------------
ACTIVE="$(gate_active_slot)"
gate_log "当前运行槽：${ACTIVE}"
if [ "${ACTIVE}" = "update" ]; then
  gate_die "当前正从 mtd1(rootfs_update) 运行，覆盖 mtd1 等于自我擦除。请先 ./switch_slot.sh --to-stock 切回原厂槽。"
fi
if [ "${ACTIVE}" = "unknown" ]; then
  gate_warn "无法自动判定当前运行槽，真实写入前请人工确认不在 mtd1 上运行"
fi

# ---------------------------------------------------------------------------
# 3. 镜像体检
# ---------------------------------------------------------------------------
[ -f "${IMAGE}" ] || gate_die "镜像不存在：${IMAGE}"
IMG_BYTES="$(gate_bytes_of "${IMAGE}")"
gate_ok "镜像：${IMAGE}（${IMG_BYTES} B = $(gate_human "${IMG_BYTES}")）"

if [ "${IMG_BYTES}" -eq 0 ]; then
  gate_die "镜像大小为 0"
fi
if [ "${IMG_BYTES}" -gt "$(( 0x03d00000 ))" ]; then
  gate_die "镜像 ${IMG_BYTES} B 超过 61 MiB 槽位，会溢出到 saf 分区，拒绝写入"
fi

MAGIC="$(gate_read_magic "${IMAGE}")"
[ "${MAGIC}" = "55424923" ] ||   gate_die "镜像头是 '${MAGIC}'，不是 UBI# (55424923)。拒绝写入非 UBI 容器。"
gate_ok "镜像 UBI# 魔数正确"

# ---------------------------------------------------------------------------
# 4. 双校验 sha256
# ---------------------------------------------------------------------------
DEV_SHA="$(gate_sha256 "${IMAGE}")"
gate_log "设备端 sha256 : ${DEV_SHA}"

if [ -n "${LOCAL_IMAGE}" ]; then
  [ -f "${LOCAL_IMAGE}" ] || gate_die "--local-image 指向的文件不存在：${LOCAL_IMAGE}"
  LOCAL_SHA="$(gate_sha256 "${LOCAL_IMAGE}")"
  gate_log "本地   sha256 : ${LOCAL_SHA}（${LOCAL_IMAGE}）"
elif [ -n "${LOCAL_SHA}" ]; then
  LOCAL_SHA="$(printf '%s' "${LOCAL_SHA}" | tr 'A-F' 'a-f')"
  gate_log "本地   sha256 : ${LOCAL_SHA}（由 --local-sha256 提供）"
fi

if [ -n "${LOCAL_SHA}" ] && [ "${LOCAL_SHA}" != "${DEV_SHA}" ]; then
  gate_die "双校验失败：本地 ${LOCAL_SHA} != 设备端 ${DEV_SHA}，传输不完整，立即中止"
fi

if [ -n "${EXPECT_SHA}" ]; then
  EXPECT_LOWER="$(printf '%s' "${EXPECT_SHA}" | tr 'A-F' 'a-f')"
  if [ "${DEV_SHA}" != "${EXPECT_LOWER}" ]; then
    gate_die "设备端 sha256 ${DEV_SHA} != 期望 ${EXPECT_LOWER}，立即中止"
  fi
  gate_ok "设备端 sha256 与 MANIFEST 期望值一致"
fi

if [ -z "${LOCAL_SHA}" ] && [ -z "${EXPECT_SHA}" ]; then
  if [ "${GATE_DRY_RUN}" = "0" ]; then
    gate_die "真实写入至少需要 --local-image / --local-sha256 / --expect-sha256 之一，否则双校验不成立"
  fi
  gate_warn "干跑：未提供任何对照 sha256，真实写入时会被拒绝"
fi
gate_ok "sha256 校验通过"

# ---------------------------------------------------------------------------
# 5. 剩余空间
# ---------------------------------------------------------------------------
IMG_DIR="$(cd "$(dirname "${IMAGE}")" && pwd)"
FREE_BYTES="$(gate_free_bytes_of_dir "${IMG_DIR}")"
gate_log "镜像目录 ${IMG_DIR} 可用空间：$(gate_human "${FREE_BYTES}")"
if [ -n "${FREE_BYTES}" ] && [ "${FREE_BYTES}" -ge 0 ] && [ "${FREE_BYTES}" -lt "$(( IMG_BYTES / 2 ))" ]; then
  gate_warn "可用空间不足镜像一半，写入期间可能失败"
fi

# ---------------------------------------------------------------------------
# 6. mtd1 是否已被 UBI 附着（附着状态下 ubiformat 会失败，需先 detach）
# ---------------------------------------------------------------------------
ATTACHED=""
for d in "${GATE_ROOT_PREFIX}"/sys/class/ubi/ubi*; do
  [ -d "${d}" ] || continue
  n="$(cat "${d}/mtd_num" 2>/dev/null || true)"
  if [ "${n}" = "1" ]; then
    ATTACHED="${d}"
    break
  fi
done
if [ -n "${ATTACHED}" ]; then
  gate_warn "mtd1 当前被 ${ATTACHED} 附着。ubiformat 前需要 ubidetach（仅卸载，不擦写）。"
  gate_run ubidetach -m 1 || gate_die "ubidetach -m 1 失败"
else
  gate_ok "mtd1 未被 UBI 附着，可直接 ubiformat"
fi

# ---------------------------------------------------------------------------
# 7. 原厂槽完好性（回退底座）
# ---------------------------------------------------------------------------
gate_stock_slot_intact || gate_die "原厂槽 mtd2 不完好，缺少回退底座，禁止安装"

# ---------------------------------------------------------------------------
# 8. 工具
# ---------------------------------------------------------------------------
command -v ubiformat >/dev/null 2>&1 || gate_die "缺少 ubiformat（OpenWrt 装 ubi-utils）"
gate_ok "ubiformat 可用：$(command -v ubiformat)"

# ---------------------------------------------------------------------------
# 9. 写入（唯一允许的写路径）
# ---------------------------------------------------------------------------
gate_log "------------------------------------------------------------"
gate_log "写入计划："
gate_log "  设备节点 : ${GATE_TARGET_DEV}"
gate_log "  分区名   : ${GATE_TARGET_NAME}"
gate_log "  物理偏移 : ${GATE_TARGET_OFFSET}"
gate_log "  槽位大小 : ${GATE_TARGET_SIZE} (61 MiB)"
gate_log "  镜像     : ${IMAGE} (${IMG_BYTES} B)"
gate_log "  命令     : ubiformat ${GATE_TARGET_DEV} -f ${IMAGE} -y"
gate_log "  说明     : -y 保留坏块表与擦写计数，不裸 dd 整槽"
gate_log "------------------------------------------------------------"

gate_run ubiformat "${GATE_TARGET_DEV}" -f "${IMAGE}" -y

# ---------------------------------------------------------------------------
# 10. 写后只读回验
# ---------------------------------------------------------------------------
if [ "${GATE_DRY_RUN}" = "1" ]; then
  gate_log "[dry-run] 跳过写后回验"
else
  sync
  POST_MAGIC="$(gate_read_magic "$(gate_dev_path "${GATE_TARGET_DEV}")")"
  if [ "${POST_MAGIC}" = "55424923" ]; then
    gate_ok "写后回验：mtd1 头 4 字节 = ${POST_MAGIC} (UBI#)"
  else
    gate_die "写后回验失败：mtd1 头 4 字节 = '${POST_MAGIC}'，不是 UBI#。请勿切槽，先按文档故障恢复处理。"
  fi
fi

# ---------------------------------------------------------------------------
# 11. 下一步提示（不自动切槽）
# ---------------------------------------------------------------------------
gate_log "============================================================"
gate_ok "B 槽写入流程结束（原厂 mtd2 全程未动）"
gate_log "下一步是「切槽」，本脚本不会自动执行："
gate_log "  A) 有串口：./switch_slot.sh --to-update --method cfe-serial"
gate_log "  B) 免串口：./switch_slot.sh --to-update --method vendor-telnet"
gate_log "回切原厂：./rollback_to_stock.sh"
gate_log "============================================================"
exit 0
