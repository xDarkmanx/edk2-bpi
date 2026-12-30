#!/bin/bash
# scripts/create-sd-image.sh - firmware SD card image for the BPI-R4.
#
# GPT + bl2 + fip (BL31 + EDK2) + the BL2 for the SPI NAND, nothing else: the
# partitions of the OS (ESP, root) are created by the installer or by hand in
# the free space after the bl2-snand partition. Works without root and without
# loop devices: only the image file, sgdisk and dd are used. Runs inside the
# build container (make create-sd-image / make uefi-image).
#
# Parameters (via env):
#   RAM       = 4g | 8g          (default: 8g)
#   IMAGE_MB  = image size, MiB  (default: 25; at least 25 - the bl2-snand
#               partition ends at sector 49151 and the backup GPT needs the
#               disk tail)
#   COMPRESS  = 0 | 1            (xz-compress the ready image)
#
# Layout (512-byte sectors; bl2/env/factory sit where the BananaPi layout has them):
#   1  bl2         34     .. 8191    attribute 2 (what the BootROM looks for)
#   2  u-boot-env  8192   .. 9215    (reserved, unused)
#   3  factory     9216   .. 13311   (reserved, unused)
#   4  fip         13312  .. 46079   16 MiB instead of 2 MiB: EDK2 does not fit in 2 MiB
#   5  bl2-snand   47104  .. 49151   BL2 for the SPI NAND: the same firmware
#                                  for booting from the NAND, put there from the
#                                  UEFI shell with the nandupdate command
#      free        49152  .. end     for the OS; on a bigger card move the backup
#                                  GPT to the real end first: sgdisk -e /dev/sdX
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

RAM="${RAM:-8g}"
IMAGE_MB="${IMAGE_MB:-25}"
COMPRESS="${COMPRESS:-0}"

case "${RAM}" in
    4g|8g) ;;
    *) log_error "RAM must be 4g or 8g (got: ${RAM})" ;;
esac

# The bl2-snand partition ends at sector 49151; the backup GPT takes the disk
# tail.
IMAGE_MIN_MB=25
case "${IMAGE_MB}" in
    ''|*[!0-9]*) log_error "IMAGE_MB must be an integer (got: ${IMAGE_MB})" ;;
esac
if [ "${IMAGE_MB}" -lt "${IMAGE_MIN_MB}" ]; then
    log_error "IMAGE_MB=${IMAGE_MB} is too small: at least ${IMAGE_MIN_MB} is needed for the bl2-snand partition"
fi

SUFFIX="sdmmc-${RAM}-uefi"
BL2_FILE="${OUTPUT_DIR}/atf/bl2-${SUFFIX}.img"
FIP_FILE="${OUTPUT_DIR}/atf/fip-${SUFFIX}.bin"
BL2_NAND_FILE="${OUTPUT_DIR}/atf/bl2-snand-${RAM}-uefi.img"
IMG_DIR="${OUTPUT_DIR}/images"

check_command sgdisk
check_command dd

if [ ! -f "${BL2_FILE}" ] || [ ! -f "${FIP_FILE}" ] || [ ! -f "${BL2_NAND_FILE}" ]; then
    log_error "BL2, FIP or the BL2 for the SPI NAND not found (${SUFFIX}). Run: make atf-build RAM=${RAM}"
fi

mkdir -p "${IMG_DIR}"

IMAGE_NAME="bpi-r4-${SUFFIX}-$(date +%Y%m%d-%H%M).img"
# Path as seen on the host (IMG_DIR is the container mount): used in the hints
IMAGE_REL="output/images/${IMAGE_NAME}"
IMAGE_PATH="${IMG_DIR}/${IMAGE_NAME}"

log_info "Creating the firmware SD image for the BPI-R4..."
log_info "  BL2:        ${BL2_FILE} ($(stat -c%s "${BL2_FILE}") bytes)"
log_info "  FIP:        ${FIP_FILE} ($(stat -c%s "${FIP_FILE}") bytes)"
log_info "  BL2 (NAND): ${BL2_NAND_FILE} ($(stat -c%s "${BL2_NAND_FILE}") bytes)"
log_info "  Image:      ${IMAGE_PATH} (${IMAGE_MB} MiB)"

# === 1. Image file ===
log_info "1. Creating the image file..."
dd if=/dev/zero of="${IMAGE_PATH}" bs=1M count="${IMAGE_MB}" status=none

# === 2. GPT ===
log_info "2. Writing the GPT..."
sgdisk -o "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 1:34:8191     -A 1:set:2  -t 1:8300 -c 1:"bl2"        "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 2:8192:9215   -A 2:set:63 -t 2:8300 -c 2:"u-boot-env" "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 3:9216:13311  -A 3:set:63 -t 3:8300 -c 3:"factory"    "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 4:13312:46079 -A 4:set:63 -t 4:8300 -c 4:"fip"        "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 5:47104:49151 -A 5:set:63 -t 5:8300 -c 5:"bl2-snand" "${IMAGE_PATH}" >/dev/null

# === 3. BL2 and FIP at the partition offsets ===
log_info "3. Writing BL2 (sector 34), FIP (sector 13312) and the BL2 for the SPI NAND (sector 47104)..."
dd if="${BL2_FILE}" of="${IMAGE_PATH}" bs=512 seek=34 conv=notrunc status=none
dd if="${FIP_FILE}" of="${IMAGE_PATH}" bs=512 seek=13312 conv=notrunc status=none
dd if="${BL2_NAND_FILE}" of="${IMAGE_PATH}" bs=512 seek=47104 conv=notrunc status=none

# === 4. Check ===
log_info "4. Checking the layout..."
echo
sgdisk -p "${IMAGE_PATH}"
echo

# === 5. Checksum ===
( cd "${IMG_DIR}" && sha256sum "${IMAGE_NAME}" > "${IMAGE_NAME}.sha256" )
log_success "Checksum: ${IMAGE_NAME}.sha256"

# === 6. Compression (optional) ===
if [ "${COMPRESS}" = "1" ]; then
    log_info "Compressing the image (xz)..."
    xz -f -T0 "${IMAGE_PATH}"
    log_success "Compressed image: ${IMAGE_PATH}.xz"
    log_info "Write: xzcat ${IMAGE_PATH}.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync"
else
    log_info "Write: sudo dd if=${IMAGE_REL} of=/dev/sdX bs=4M status=progress conv=fsync"
fi

log_info ""
log_info "Boot from the SD card: DIP switches all down (SNFI -> SD), card in the slot, console 115200 8n1."
log_info "BootROM -> BL2 (bl2 partition) -> FIP (fip partition: BL31 + BL33) -> UEFI."
log_info "SPI NAND: in the UEFI shell run nandupdate. It takes the BL2 for the NAND and the FIP from"
log_info "  this card and writes them into the NAND; from then on the board boots from the NAND."
log_info "Partitions for the OS (ESP, root) go into the free space after sector 49152."
log_success "Image ready: ${IMAGE_REL}"
