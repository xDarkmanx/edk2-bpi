#!/bin/bash
# scripts/build-atf.sh - build TF-A for the BPI-R4 (MT7988): BL2 + BL31 + FIP.
#
# Runs inside the build container (make atf-build). Results:
#   output/atf/bl2-<boot>-<ram>-uefi.img   - BL2 (goes to the bl2 partition)
#   output/atf/fip-<boot>-<ram>-uefi.bin   - FIP: BL31 + BL33 = EDK2
#
# Parameters (via env):
#   RAM      = 4g | 8g                          (default: 8g)
#   BOOT     = sdmmc | spim-nand | emmc | nor   (default: sdmmc; only sdmmc is
#              verified, the other boot devices of BL2 were not debugged here)
#   BL33     = edk2 | <path to file>            (default: edk2 =
#              output/edk2/BL33_AP_UEFI.Fv from make edk2-build)
#   COMPRESS = 0 | 1                            (xz for BL31/BL33 inside the FIP)
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

RAM="${RAM:-8g}"
BOOT="${BOOT:-sdmmc}"
BL33="${BL33:-edk2}"
COMPRESS="${COMPRESS:-0}"

OUT_DIR="${OUTPUT_DIR}/atf"

case "${RAM}" in
    4g) DDR4_4BG_MODE=0 ;;
    8g) DDR4_4BG_MODE=1 ;;
    *)  log_error "RAM must be 4g or 8g (got: ${RAM})" ;;
esac

case "${BOOT}" in
    sdmmc|spim-nand|emmc|nor) ;;
    *)  log_error "BOOT must be sdmmc, spim-nand, emmc or nor (got: ${BOOT})" ;;
esac

case "${BL33}" in
    edk2) BL33_FILE="${OUTPUT_DIR}/edk2/BL33_AP_UEFI.Fv" ;;
    /*)    BL33_FILE="${BL33}" ;;
    *)    log_error "BL33 must be edk2 or an absolute path to a BL33 file (got: ${BL33})" ;;
esac

[ -d "${ATF_SRC_DIR}/.git" ] || log_error "TF-A sources are not fetched. Run: make atf-fetch"
check_cross_gcc

[ -f "${BL33_FILE}" ] || log_error "BL33 not found: ${BL33_FILE}. For EDK2 run: make edk2-build"

# === 1. Clean the previous build ===
cd "${ATF_SRC_DIR}"
log_info "Cleaning the previous build (BOOT_DEVICE=${BOOT})..."
make -f Makefile PLAT=mt7988 BOOT_DEVICE="${BOOT}" clean >/dev/null 2>&1 || true
rm -f uefi-bl33.Fv

# === 2. BL33 inside the TF-A tree ===
# BL33 has to live inside the tree: the path ends up in the FIP metadata as the name.
cp "${BL33_FILE}" uefi-bl33.Fv
BL33_SIZE=$(stat -c%s uefi-bl33.Fv)
log_info "BL33: ${BL33_FILE} (${BL33_SIZE} bytes)"

# === 3. Build flags ===
local_extra=""
[ "${DDR4_4BG_MODE}" -eq 1 ] && local_extra="${local_extra} DDR4_4BG_MODE=1"
[ "${COMPRESS}" = "1" ] && local_extra="${local_extra} FIP_COMPRESS=1"

# The string shows up on UART: NOTICE:  BL2: v2.14.0(release):<BUILD_STRING>
BUILD_STRING="bpi-r4-uefi-${BOOT}-${RAM}-$(git rev-parse --short HEAD)"

# === 4. Build ===
log_info "Building TF-A (BL2 + BL31 + FIP)..."
log_info "  Platform:   mt7988"
log_info "  Boot from:  ${BOOT}"
log_info "  Memory:     DDR4 ${RAM} (DDR4_4BG_MODE=${DDR4_4BG_MODE})"
log_info "  FIP xz:     ${COMPRESS}"
log_info "  String:     ${BUILD_STRING}"

make -f Makefile \
    PLAT=mt7988 \
    BOOT_DEVICE="${BOOT}" \
    ${local_extra} \
    DRAM_USE_COMB=1 \
    DRAM_USE_DDR4=1 \
    BL33=uefi-bl33.Fv \
    USE_MKIMAGE=1 \
    MKIMAGE=/usr/bin/mkimage \
    BUILD_STRING="${BUILD_STRING}" \
    all fip

# === 5. Results ===
SUFFIX="${BOOT}-${RAM}-uefi"
[ -f build/mt7988/release/bl2.img ] || log_error "bl2.img was not built"
[ -f build/mt7988/release/fip.bin ] || log_error "fip.bin was not built"

mkdir -p "${OUT_DIR}"
cp build/mt7988/release/bl2.img "${OUT_DIR}/bl2-${SUFFIX}.img"
cp build/mt7988/release/fip.bin "${OUT_DIR}/fip-${SUFFIX}.bin"
log_success "bl2-${SUFFIX}.img -> output/atf/"
log_success "fip-${SUFFIX}.bin -> output/atf/"

# === 6. Size checks against the SD layout (scripts/create-sd-image.sh) ===
BL2_SIZE=$(stat -c%s "${OUT_DIR}/bl2-${SUFFIX}.img")
FIP_SIZE=$(stat -c%s "${OUT_DIR}/fip-${SUFFIX}.bin")
BL2_MAX=$(( (8191 - 34 + 1) * 512 ))      # bl2 partition: sectors 34..8191
FIP_MAX=$(( 32768 * 512 ))                # fip partition: 16 MiB

log_info "Sizes: bl2 ${BL2_SIZE} (max ${BL2_MAX}), fip ${FIP_SIZE} (max ${FIP_MAX})"
if [ "${BL2_SIZE}" -gt "${BL2_MAX}" ]; then
    log_error "bl2.img does not fit the bl2 partition on the SD card"
fi
if [ "${FIP_SIZE}" -gt "${FIP_MAX}" ]; then
    log_error "fip.bin does not fit the fip partition (16 MiB). Shrink EDK2 or set COMPRESS=1"
fi
if [ "${BL33_SIZE}" -gt $(( 2 * 1024 * 1024 )) ]; then
    log_warning "BL33 is larger than 2 MiB: the FIP only works with the BL2 from this project (patches/atf lifts the limit)"
fi

log_info "=== TF-A ==="
log_info "  commit:        $(git rev-parse --short HEAD)"
log_info "  BOOT_DEVICE:   ${BOOT}"
log_info "  RAM:           ${RAM} (DDR4_4BG_MODE=${DDR4_4BG_MODE})"
log_info "  BUILD_STRING:  ${BUILD_STRING}"
log_success "TF-A build done (${SUFFIX})"
