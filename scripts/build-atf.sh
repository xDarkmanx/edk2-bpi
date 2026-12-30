#!/bin/bash
# scripts/build-atf.sh - build TF-A for the BPI-R4 (MT7988): BL2 + BL31 + FIP.
#
# Runs inside the build container (make atf-build). Results:
#   output/atf/bl2-<boot>-<ram>-uefi.img   - BL2 (goes to the bl2 partition)
#   output/atf/fip-<boot>-<ram>-uefi.bin   - FIP: BL31 + BL33 = EDK2
#   With BOOT=sdmmc also, because the SD image is the installer for the SPI
#   NAND as well:
#   output/atf/bl2-snand-<ram>-uefi.img    - BL2 for the SPI NAND (goes to the
#                                            bl2-snand partition, from there
#                                            into the NAND by nandupdate)
#
# Parameters (via env):
#   RAM      = 4g | 8g                          (default: 8g)
#   BOOT     = sdmmc | snand | spim-nand | emmc | nor   (default: sdmmc; only
#              sdmmc is verified, the other boot devices of BL2 were not
#              debugged here)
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

# The BL2 that boots from the SPI NAND reads its FIP at 0x580000 and, as it is
# built by TF-A, takes a 2 MiB window there. Our FIP is larger than 2 MiB, so
# the window is widened up to the NVRAM region at 0x980000: the fip partition
# of the device tree (DeviceTree/bpi-r4.dts).
NAND_FIP_BASE=0x580000
NAND_FIP_SIZE=0x400000

case "${RAM}" in
    4g) DDR4_4BG_MODE=0 ;;
    8g) DDR4_4BG_MODE=1 ;;
    *)  log_error "RAM must be 4g or 8g (got: ${RAM})" ;;
esac

case "${BOOT}" in
    sdmmc|snand|spim-nand|emmc|nor) ;;
    *)  log_error "BOOT must be sdmmc, snand, spim-nand, emmc or nor (got: ${BOOT})" ;;
esac

case "${BL33}" in
    edk2) BL33_FILE="${OUTPUT_DIR}/edk2/BL33_AP_UEFI.Fv" ;;
    /*)    BL33_FILE="${BL33}" ;;
    *)    log_error "BL33 must be edk2 or an absolute path to a BL33 file (got: ${BL33})" ;;
esac

[ -d "${ATF_SRC_DIR}/.git" ] || log_error "TF-A sources are not fetched. Run: make atf-fetch"
check_cross_gcc

[ -f "${BL33_FILE}" ] || log_error "BL33 not found: ${BL33_FILE}. For EDK2 run: make edk2-build"

BL33_SIZE=$(stat -c%s "${BL33_FILE}")
log_info "BL33: ${BL33_FILE} (${BL33_SIZE} bytes)"

# === 1. Build flags ===
local_extra=""
[ "${DDR4_4BG_MODE}" -eq 1 ] && local_extra="${local_extra} DDR4_4BG_MODE=1"
[ "${COMPRESS}" = "1" ] && local_extra="${local_extra} FIP_COMPRESS=1"

# The string shows up on UART: NOTICE:  BL2: v2.14.0(release):<BUILD_STRING>
# It is the same for every boot device: BL31 has to be identical in the FIP of
# the SD card and in the FIP of the SPI NAND.
BUILD_STRING="bpi-r4-uefi-${RAM}-$(cd "${ATF_SRC_DIR}" && git rev-parse --short HEAD)"

# BL31 carries the time of its compilation ("Built : ...", __TIME__/__DATE__
# of TF-A by default). One value for the whole run: otherwise the FIPs of the
# two builds differ in that one string alone.
BUILD_MESSAGE_TIMESTAMP="\"$(LC_ALL=C date -u +'%H:%M:%S, %b %d %Y')\""

log_info "Building TF-A (BL2 + BL31 + FIP)..."
log_info "  Platform:   mt7988"
log_info "  Memory:     DDR4 ${RAM} (DDR4_4BG_MODE=${DDR4_4BG_MODE})"
log_info "  FIP xz:     ${COMPRESS}"
log_info "  String:     ${BUILD_STRING}"
log_info "  Built:      ${BUILD_MESSAGE_TIMESTAMP}"

# build_one <boot device> <directory for bl2.img and fip.bin> [make variables]:
# one full build of TF-A for one boot device of BL2.
build_one() {
    local boot="$1" dest="$2"
    shift 2

    cd "${ATF_SRC_DIR}"
    log_info "Boot from ${boot}: cleaning the previous build..."
    make -f Makefile PLAT=mt7988 BOOT_DEVICE="${boot}" clean >/dev/null 2>&1 || true
    rm -f uefi-bl33.Fv

    # BL33 has to live inside the tree: the path ends up in the FIP metadata
    # as the name.
    cp "${BL33_FILE}" uefi-bl33.Fv

    make -f Makefile \
        PLAT=mt7988 \
        BOOT_DEVICE="${boot}" \
        "$@" \
        ${local_extra} \
        DRAM_USE_COMB=1 \
        DRAM_USE_DDR4=1 \
        BL33=uefi-bl33.Fv \
        USE_MKIMAGE=1 \
        MKIMAGE=/usr/bin/mkimage \
        BUILD_STRING="${BUILD_STRING}" \
        BUILD_MESSAGE_TIMESTAMP="${BUILD_MESSAGE_TIMESTAMP}" \
        all fip

    rm -f uefi-bl33.Fv
    [ -f build/mt7988/release/bl2.img ] || log_error "bl2.img was not built (BOOT_DEVICE=${boot})"
    [ -f build/mt7988/release/fip.bin ] || log_error "fip.bin was not built (BOOT_DEVICE=${boot})"
    mkdir -p "${dest}"
    cp build/mt7988/release/bl2.img "${dest}/bl2.img"
    cp build/mt7988/release/fip.bin "${dest}/fip.bin"
}

# === 2. The boot device given by BOOT ===
mkdir -p "${OUT_DIR}"
STAGE="$(mktemp -d "${OUT_DIR}/.stage.XXXXXX")"
trap 'rm -rf "${STAGE}"' EXIT

SUFFIX="${BOOT}-${RAM}-uefi"
build_one "${BOOT}" "${STAGE}/main"

cp "${STAGE}/main/bl2.img" "${OUT_DIR}/bl2-${SUFFIX}.img"
cp "${STAGE}/main/fip.bin" "${OUT_DIR}/fip-${SUFFIX}.bin"
log_success "bl2-${SUFFIX}.img -> output/atf/"
log_success "fip-${SUFFIX}.bin -> output/atf/"

# === 3. BL2 for the SPI NAND ===
# The SD image carries this BL2 too: the BootROM reads it from the SPI NAND
# through the SNFI controller (BOOT_DEVICE=snand) when the NAND holds a valid
# one, and from then on the board boots from the NAND. The FIP is shared with
# the SD card, so both builds have to produce the same FIP.
if [ "${BOOT}" = "sdmmc" ]; then
    build_one snand "${STAGE}/nand" OVERRIDE_FIP_BASE="${NAND_FIP_BASE}" OVERRIDE_FIP_SIZE="${NAND_FIP_SIZE}"
    if ! cmp -s "${STAGE}/nand/fip.bin" "${OUT_DIR}/fip-${SUFFIX}.bin"; then
        log_error "fip.bin differs between BOOT_DEVICE=sdmmc and snand, but one FIP must boot from the SD card and from the SPI NAND"
    fi
    cp "${STAGE}/nand/bl2.img" "${OUT_DIR}/bl2-snand-${RAM}-uefi.img"
    log_success "bl2-snand-${RAM}-uefi.img -> output/atf/ (SPI NAND, installed by nandupdate)"
fi

# === 4. Size checks ===
# Against the SD layout (scripts/create-sd-image.sh) and against the room the
# SPI NAND layout leaves.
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
if [ -f "${OUT_DIR}/bl2-snand-${RAM}-uefi.img" ]; then
    BL2_NAND_SIZE=$(stat -c%s "${OUT_DIR}/bl2-snand-${RAM}-uefi.img")
    # bl2-snand partition: sectors 47104..49151 (1 MiB)
    if [ "${BL2_NAND_SIZE}" -gt $(( 2048 * 512 )) ]; then
        log_error "bl2-snand does not fit the bl2-snand partition on the SD card (1 MiB)"
    fi
    if [ "${FIP_SIZE}" -gt "${NAND_FIP_SIZE}" ]; then
        log_error "fip.bin does not fit the SPI NAND between the BL2 and the UEFI variables (${NAND_FIP_SIZE} bytes at ${NAND_FIP_BASE}). Shrink EDK2 or set COMPRESS=1"
    fi
fi
if [ "${BL33_SIZE}" -gt $(( 2 * 1024 * 1024 )) ]; then
    log_warning "BL33 is larger than 2 MiB: the FIP only works with the BL2 from this project (patches/atf lifts the limit)"
fi

log_info "=== TF-A ==="
log_info "  commit:        $(cd "${ATF_SRC_DIR}" && git rev-parse --short HEAD)"
log_info "  BOOT_DEVICE:   ${BOOT}"
log_info "  RAM:           ${RAM} (DDR4_4BG_MODE=${DDR4_4BG_MODE})"
log_info "  BUILD_STRING:  ${BUILD_STRING}"
log_success "TF-A build done (${SUFFIX})"
