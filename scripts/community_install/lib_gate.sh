#!/usr/bin/env bash
# =============================================================================
# lib_gate.sh -- TEWA-1000G (BCM6856) 社区双槽安装「安全闸门」公共库
# =============================================================================
# 被以下脚本 source 引用：
#   preflight_check.sh / install_to_slot_b.sh / switch_slot.sh
#   rollback_to_stock.sh / sysupgrade_slot.sh
#
# 设计铁律（与 docs/GPON_M4_Community_Install_Design.md 逐条对应）：
#   1. 唯一允许写入的设备节点是 /dev/mtd1，且该分区名必须是 rootfs_update、
#      offset 必须 0x00100000、size 必须 0x03d00000。任何一项不符 -> exit 1。
#   2. /dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4 是硬黑名单，任何代码路径都不写。
#   3. 默认干跑（dry-run）；只有显式 --yes-i-understand 才允许真实写入。
#   4. 本库不打开任何串口、不连接任何网络地址、不执行 git、不生成二进制。
#   5. 写入必须走 ubiformat（保留坏块表与擦写计数），禁止裸 dd 覆盖整个槽。
# =============================================================================

set -euo pipefail

readonly GATE_VERSION="1.0.0"

# ---- 分区常量（来源：docs/DSH_MASTER_PLAYBOOK.md 3.1 + DTS 0004）----
readonly GATE_TARGET_DEV="/dev/mtd1"
readonly GATE_TARGET_NAME="rootfs_update"
readonly GATE_TARGET_OFFSET="0x00100000"
readonly GATE_TARGET_SIZE="0x03d00000"
readonly GATE_STOCK_DEV="/dev/mtd2"
readonly GATE_STOCK_NAME="rootfs"
readonly GATE_STOCK_OFFSET="0x03e00000"
readonly GATE_STOCK_SIZE="0x03d00000"
readonly GATE_ERASE_SIZE="0x00020000"

# ---- 硬黑名单：绝对禁止写入的设备节点 ----
readonly GATE_BLACKLIST_DEV="/dev/mtd0 /dev/mtd2 /dev/mtd3 /dev/mtd4"

# ---- 硬黑名单：绝对禁止写入的分区名（按名字再挡一次，防索引漂移）----
readonly GATE_BLACKLIST_NAME="nvram rootfs saf data image image_update"

# ---- CFE 危险命令拒绝清单：仅用于「输入校验」，永不作为命令执行 ----
# 这份清单是防御用的拒绝名单，配合 gate_assert_cfe_line_safe 使用；
# 任何包含其中任一 token 的 CFE 输入行都会被判定为不安全并中止。
readonly GATE_CFE_DENY="i e w wp ws kernp otpcfg saveenv"

# ---- 离线自测钩子：真机留空 ----
# GATE_ROOT_PREFIX 只用于在 PC 上跑 --dry-run 演示（把 /proc/mtd 与 /dev/mtd*
# 映射到临时目录里的假文件）。真机上它为空，所有路径就是真实的绝对路径。
GATE_ROOT_PREFIX="${GATE_ROOT_PREFIX:-}"

# ---- 运行期状态 ----
GATE_DRY_RUN=1
GATE_CONFIRM=0
GATE_DRY_EXPLICIT=0
GATE_LOG_PREFIX="gate"

# =============================================================================
# 路径辅助
# =============================================================================
gate_proc_mtd_path() { printf '%s/proc/mtd' "${GATE_ROOT_PREFIX}"; }
gate_dev_path()      { printf '%s%s' "${GATE_ROOT_PREFIX}" "${1}"; }

# =============================================================================
# 日志
# =============================================================================
gate_log()  { printf '[%s] %s\n' "${GATE_LOG_PREFIX}" "$*" >&2; }
gate_ok()   { printf '[%s] OK   %s\n' "${GATE_LOG_PREFIX}" "$*" >&2; }
gate_warn() { printf '[%s] WARN %s\n' "${GATE_LOG_PREFIX}" "$*" >&2; }
gate_die()  { printf '[%s] FAIL %s\n' "${GATE_LOG_PREFIX}" "$*" >&2; exit 1; }

gate_banner() {
  gate_log "================================================================"
  gate_log " $*"
  gate_log " 目标槽: ${GATE_TARGET_DEV} (${GATE_TARGET_NAME}) offset=${GATE_TARGET_OFFSET} size=${GATE_TARGET_SIZE}"
  gate_log " 模式  : $( [ "${GATE_DRY_RUN}" = "1" ] && echo 'DRY-RUN（不写任何 Flash）' || echo 'REAL-WRITE（已授权）' )"
  gate_log "================================================================"
}

# =============================================================================
# 参数开关
# =============================================================================
gate_set_dry_run() { GATE_DRY_RUN=1; GATE_DRY_EXPLICIT=1; }
gate_set_confirm() { GATE_CONFIRM=1; GATE_DRY_RUN=0; }

# 参数冲突检测：--dry-run 与 --yes-i-understand 不得同时出现
gate_assert_no_mode_conflict() {
  if [ "${GATE_CONFIRM}" = "1" ] && [ "${GATE_DRY_EXPLICIT}" = "1" ]; then
    gate_die "--dry-run 与 --yes-i-understand 语义冲突，已中止"
  fi
}

# 冲突检测 + 授权门禁：真实写入前的最后一道闸
gate_require_confirm() {
  if [ "${GATE_CONFIRM}" != "1" ]; then
    gate_die "拒绝真实写入：默认干跑。确认已读完 docs/GPON_M4_Community_Install_Design.md 与 FLASH_GUIDE.md 后，追加 --yes-i-understand"
  fi
  if [ "${GATE_DRY_RUN}" = "1" ]; then
    gate_die "--yes-i-understand 与 --dry-run 同时出现，语义冲突，已中止"
  fi
}

# =============================================================================
# 干跑感知的执行器
# =============================================================================
gate_run() {
  if [ "${GATE_DRY_RUN}" = "1" ]; then
    gate_log "[dry-run] 将执行: $*"
    return 0
  fi
  gate_log "[exec] $*"
  "$@"
}

# =============================================================================
# 运行环境检查
# =============================================================================
gate_require_root() {
  if [ "$(id -u 2>/dev/null || echo 1)" != "0" ]; then
    gate_die "需要 root 权限（当前 uid=$(id -u 2>/dev/null || echo '?')）"
  fi
}

gate_require_proc_mtd() {
  [ -r "$(gate_proc_mtd_path)" ] ||     gate_die "读不到 $(gate_proc_mtd_path)：本脚本必须在设备上运行，不能在 PC 上运行"
}

# =============================================================================
# /proc/mtd 解析
# =============================================================================
gate_mtd_line() {
  local want="mtd${1}:"
  awk -v want="${want}" '$1 == want { print; exit }' "$(gate_proc_mtd_path)" 2>/dev/null || true
}

gate_mtd_name() {
  local line
  line="$(gate_mtd_line "${1}")"
  [ -n "${line}" ] || { printf '%s' ''; return 0; }
  printf '%s' "${line}" | sed -n 's/.*"\(.*\)".*/\1/p'
}

gate_mtd_size() {
  local line
  line="$(gate_mtd_line "${1}")"
  [ -n "${line}" ] || { printf '%s' ''; return 0; }
  printf '%s' "${line}" | awk '{ print $2 }'
}

gate_mtd_erase() {
  local line
  line="$(gate_mtd_line "${1}")"
  [ -n "${line}" ] || { printf '%s' ''; return 0; }
  printf '%s' "${line}" | awk '{ print $3 }'
}

# 名字 -> 物理 offset（只覆盖本板 5 个固定分区）
gate_offset_of_name() {
  case "${1}" in
    nvram)         printf '%s' '0x00000000' ;;
    rootfs_update) printf '%s' '0x00100000' ;;
    rootfs)        printf '%s' '0x03e00000' ;;
    saf)           printf '%s' '0x07b00000' ;;
    data)          printf '%s' '0x0fb00000' ;;
    *)             printf '%s' '' ;;
  esac
}

# =============================================================================
# 黑名单闸门
# =============================================================================
gate_is_blacklisted_dev() {
  local dev real tok
  dev="${1}"
  real="$(readlink -f "$(gate_dev_path "${dev}")" 2>/dev/null || printf '%s' "${dev}")"
  for tok in ${GATE_BLACKLIST_DEV}; do
    [ "${dev}" = "${tok}" ] && return 0
    [ "${real}" = "${tok}" ] && return 0
  done
  return 1
}

gate_is_blacklisted_name() {
  local name tok
  name="${1}"
  for tok in ${GATE_BLACKLIST_NAME}; do
    [ "${name}" = "${tok}" ] && return 0
  done
  return 1
}

# 任何写操作前必须调用：只要目标是黑名单 -> 立即 exit 1
gate_assert_writable_target() {
  local dev="${1}"
  if gate_is_blacklisted_dev "${dev}"; then
    gate_die "黑名单命中：${dev} 属于 mtd0/mtd2/mtd3/mtd4 之一，绝对禁止写入"
  fi
  if [ "${dev}" != "${GATE_TARGET_DEV}" ]; then
    gate_die "目标设备必须是 ${GATE_TARGET_DEV}，实际是 ${dev}"
  fi
  gate_ok "目标设备通过黑名单校验：${dev}"
}

# =============================================================================
# 目标槽解析：索引 1 + 名字 rootfs_update + offset/size 三重确认
# =============================================================================
gate_resolve_target() {
  local name size erase off
  gate_require_proc_mtd

  name="$(gate_mtd_name 1)"
  size="$(gate_mtd_size 1)"
  erase="$(gate_mtd_erase 1)"

  [ -n "${name}" ] || gate_die "$(gate_proc_mtd_path) 中找不到 mtd1"
  [ "${name}" = "${GATE_TARGET_NAME}" ] ||     gate_die "mtd1 的名字是 '${name}'，不是 '${GATE_TARGET_NAME}'：分区表与预期不符，已中止"
  if gate_is_blacklisted_name "${name}"; then
    gate_die "mtd1 命中了分区名黑名单（'${name}'），已中止"
  fi

  off="$(gate_offset_of_name "${name}")"
  [ "${off}" = "${GATE_TARGET_OFFSET}" ] ||     gate_die "rootfs_update 的 offset 推算是 ${off}，预期 ${GATE_TARGET_OFFSET}，已中止"

  [ "${size}" = "03d00000" ] ||     gate_die "mtd1 的 size 是 ${size}，预期 03d00000（61 MiB），已中止"
  [ "${erase}" = "00020000" ] ||     gate_warn "mtd1 的 erasesize 是 ${erase}，预期 00020000（128 KiB），请复核"

  [ -e "$(gate_dev_path "${GATE_TARGET_DEV}")" ] ||     gate_die "${GATE_TARGET_DEV} 不存在（设备节点缺失）"

  gate_ok "目标槽确认：${GATE_TARGET_DEV} = ${name} @ ${off} size ${size} erase ${erase}"
}

# =============================================================================
# 原厂槽 mtd2 完好性（只读检查，绝不写）
# =============================================================================
gate_stock_slot_intact() {
  local name size magic
  name="$(gate_mtd_name 2)"
  size="$(gate_mtd_size 2)"
  if [ "${name}" != "${GATE_STOCK_NAME}" ]; then
    gate_warn "mtd2 名字是 '${name}'，预期 '${GATE_STOCK_NAME}'"
    return 1
  fi
  if [ "${size}" != "03d00000" ]; then
    gate_warn "mtd2 size 是 ${size}，预期 03d00000"
    return 1
  fi
  magic="$(gate_read_magic "$(gate_dev_path "${GATE_STOCK_DEV}")")"
  if [ "${magic}" != "55424923" ]; then
    gate_warn "mtd2 头 4 字节是 '${magic}'，不是 UBI# (55424923)"
    return 1
  fi
  gate_ok "原厂槽 mtd2 完好（rootfs @ 0x03e00000, UBI# 魔数正确）"
  return 0
}

# =============================================================================
# 只读魔数读取（入参是「已解析好的真实路径」，不做前缀拼接）
# =============================================================================
gate_read_magic() {
  local path="${1}" out=""
  [ -r "${path}" ] || { printf '%s' ''; return 0; }
  if command -v od >/dev/null 2>&1; then
    out="$(dd if="${path}" bs=1 count=4 2>/dev/null | od -An -tx1 | tr -d ' \n' || true)"
  elif command -v hexdump >/dev/null 2>&1; then
    out="$(dd if="${path}" bs=1 count=4 2>/dev/null | hexdump -v -e '4/1 "%02x"' || true)"
  fi
  printf '%s' "${out}"
}

# =============================================================================
# 当前运行槽判定（只读）
# =============================================================================
gate_active_slot() {
  local n=""
  if [ -r "${GATE_ROOT_PREFIX}/sys/class/ubi/ubi0/mtd_num" ]; then
    n="$(cat "${GATE_ROOT_PREFIX}/sys/class/ubi/ubi0/mtd_num" 2>/dev/null || true)"
  fi
  case "${n}" in
    1) printf '%s' 'update' ;;
    2) printf '%s' 'stock'  ;;
    *) printf '%s' 'unknown' ;;
  esac
}

# Boot image 值：Linux 侧无权威读取路径，按可信度降级尝试，最后如实报 unknown
gate_boot_image_value() {
  local v=""
  if command -v nvram >/dev/null 2>&1; then
    v="$(nvram get boot_image 2>/dev/null || true)"
    [ -n "${v}" ] || v="$(nvram get bootimage 2>/dev/null || true)"
    [ -n "${v}" ] || v="$(nvram get BootImage 2>/dev/null || true)"
  fi
  if [ -z "${v}" ] && [ -r "${GATE_ROOT_PREFIX}/proc/nvram/boot_image" ]; then
    v="$(cat "${GATE_ROOT_PREFIX}/proc/nvram/boot_image" 2>/dev/null || true)"
  fi
  if [ -z "${v}" ] && [ -r "${GATE_ROOT_PREFIX}/data/boot_state_0" ]; then
    v="hint:$(tr -d '\r\n' < "${GATE_ROOT_PREFIX}/data/boot_state_0" 2>/dev/null || true)"
  fi
  if [ -z "${v}" ]; then
    printf '%s' 'unknown'
  else
    printf '%s' "${v}"
  fi
}

# =============================================================================
# 空间检查
# =============================================================================
gate_bytes_of() {
  local p="${1}"
  [ -f "${p}" ] || { printf '0'; return 0; }
  if command -v stat >/dev/null 2>&1; then
    stat -c %s "${p}" 2>/dev/null || printf '0'
  else
    wc -c < "${p}" | tr -d ' '
  fi
}

gate_free_bytes_of_dir() {
  local d="${1}"
  df -k "${d}" 2>/dev/null | awk 'NR==2 { print $4 * 1024; exit }' || printf '0'
}

# =============================================================================
# sha256
# =============================================================================
gate_sha256() {
  local f="${1}"
  [ -f "${f}" ] || gate_die "文件不存在：${f}"
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "${f}" | awk '{ print $1 }'
  elif command -v busybox >/dev/null 2>&1; then
    busybox sha256sum "${f}" | awk '{ print $1 }'
  else
    gate_die "找不到 sha256sum / busybox，无法做双校验"
  fi
}

# =============================================================================
# CFE 输入行安全校验（拒绝名单，永不执行）
# =============================================================================
gate_assert_cfe_line_safe() {
  local line="${1}" tok
  for tok in ${GATE_CFE_DENY}; do
    case " ${line} " in
      *" ${tok} "*) gate_die "CFE 输入行含被禁 token，已中止：${line}" ;;
    esac
  done
  gate_ok "CFE 输入行通过拒绝名单校验"
}

# =============================================================================
# 人类可读大小
# =============================================================================
gate_human() {
  local b="${1:-0}"
  awk -v b="${b}" 'BEGIN {
    split("B KiB MiB GiB", u, " "); i = 1;
    while (b >= 1024 && i < 4) { b /= 1024; i++ }
    printf "%.2f %s", b, u[i]
  }'
}

gate_lib_version() { printf '%s' "${GATE_VERSION}"; }
