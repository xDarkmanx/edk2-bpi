#!/bin/bash
# scripts/create-sd-image.sh - SD card image with UEFI for the BPI-R4.
#
# GPT + bl2 + fip (BL31 + EDK2) + ESP. Works without root and without loop
# devices: only the image file, sgdisk, dd and mkfs.vfat are used. Runs inside
# the build container (make create-sd-image / make uefi-image).
#
# Parameters (via env):
#   RAM       = 4g | 8g                 (default: 8g)
#   ESP_MB    = ESP partition size, MiB (default: 512; GRUB, kernel, initrd
#               and DTB have to fit there)
#   IMAGE_MB  = image size, MiB         (default: auto = ESP_MB + 24; an
#               explicit value has to fit the ESP, otherwise error)
#   COMPRESS  = 0 | 1                   (xz-compress the ready image)
#
# Layout (512-byte sectors; bl2/env/factory sit where the BananaPi layout has them):
#   1  bl2         34     .. 8191    attribute 2 (what the BootROM looks for)
#   2  u-boot-env  8192   .. 9215    (reserved, unused)
#   3  factory     9216   .. 13311   (reserved, unused)
#   4  fip         13312  .. 46079   16 MiB instead of 2 MiB: EDK2 does not fit in 2 MiB
#   5  ESP         47104  .. +ESP_MB FAT32
#
# Optional ESP contents: directory esp/ in the project root (files and
# directories are copied into the partition as is, e.g. EFI/BOOT/BOOTAA64.EFI).
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

RAM="${RAM:-8g}"
ESP_MB="${ESP_MB:-512}"
IMAGE_MB="${IMAGE_MB:-auto}"
COMPRESS="${COMPRESS:-0}"

case "${RAM}" in
    4g|8g) ;;
    *) log_error "RAM must be 4g or 8g (got: ${RAM})" ;;
esac
case "${ESP_MB}" in
    ''|*[!0-9]*) log_error "ESP_MB must be an integer (got: ${ESP_MB})" ;;
esac

# The ESP starts at sector 47104 (23 MiB). Image tail: end of the partition + GPT.
ESP_START_MB=23
IMAGE_TAIL_MB=1
if [ "${IMAGE_MB}" = "auto" ]; then
    IMAGE_MB=$(( ESP_START_MB + ESP_MB + IMAGE_TAIL_MB ))
else
    case "${IMAGE_MB}" in
        ''|*[!0-9]*) log_error "IMAGE_MB must be a number or auto (got: ${IMAGE_MB})" ;;
    esac
    if [ "${IMAGE_MB}" -lt $(( ESP_START_MB + ESP_MB + IMAGE_TAIL_MB )) ]; then
        log_error "IMAGE_MB=${IMAGE_MB} is too small for ESP_MB=${ESP_MB}: at least $(( ESP_START_MB + ESP_MB + IMAGE_TAIL_MB )) is needed (or pass IMAGE_MB=auto)"
    fi
fi

SUFFIX="sdmmc-${RAM}-uefi"
BL2_FILE="${OUTPUT_DIR}/atf/bl2-${SUFFIX}.img"
FIP_FILE="${OUTPUT_DIR}/atf/fip-${SUFFIX}.bin"
IMG_DIR="${OUTPUT_DIR}/images"

check_command sgdisk
check_command mkfs.vfat
check_command dd

if [ ! -f "${BL2_FILE}" ] || [ ! -f "${FIP_FILE}" ]; then
    log_error "BL2 or FIP not found (${SUFFIX}). Run: make atf-build RAM=${RAM}"
fi

mkdir -p "${IMG_DIR}"

IMAGE_NAME="bpi-r4-${SUFFIX}-$(date +%Y%m%d-%H%M).img"
IMAGE_PATH="${IMG_DIR}/${IMAGE_NAME}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

log_info "Creating the SD image with UEFI for the BPI-R4..."
log_info "  BL2:   ${BL2_FILE} ($(stat -c%s "${BL2_FILE}") bytes)"
log_info "  FIP:   ${FIP_FILE} ($(stat -c%s "${FIP_FILE}") bytes)"
log_info "  Image: ${IMAGE_PATH} (${IMAGE_MB} MiB)"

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
sgdisk -n 5:47104:+${ESP_MB}M            -t 5:EF00 -c 5:"ESP"        "${IMAGE_PATH}" >/dev/null

# === 3. BL2 and FIP at the partition offsets ===
log_info "3. Writing BL2 (sector 34) and FIP (sector 13312)..."
dd if="${BL2_FILE}" of="${IMAGE_PATH}" bs=512 seek=34 conv=notrunc status=none
dd if="${FIP_FILE}" of="${IMAGE_PATH}" bs=512 seek=13312 conv=notrunc status=none

# === 4. ESP: a separate FAT image, then spliced in at the partition offset ===
log_info "4. Creating the ESP (FAT32, ${ESP_MB} MiB)..."
ESP_START=$(sgdisk -i 5 "${IMAGE_PATH}" | awk '/^First sector/ {print $3}')
[ -n "${ESP_START}" ] || log_error "Could not determine the first sector of the ESP"
log_info "   ESP starts at sector ${ESP_START}"

ESP_IMG="${TMP_DIR}/esp.img"
mkfs.vfat -C -F 32 -n "BPI_UEFI" "${ESP_IMG}" $(( ESP_MB * 1024 )) >/dev/null

if [ -d "${PROJECT_DIR}/esp" ] && [ -n "$(ls -A "${PROJECT_DIR}/esp" 2>/dev/null)" ]; then
    log_info "   Copying files from esp/ into the ESP..."
    check_command mcopy
    mcopy -s -i "${ESP_IMG}" "${PROJECT_DIR}/esp/"* ::
fi

dd if="${ESP_IMG}" of="${IMAGE_PATH}" bs=512 seek="${ESP_START}" conv=notrunc status=none

# === 5. Check ===
log_info "5. Checking the layout..."
echo
sgdisk -p "${IMAGE_PATH}"
echo

# === 6. Checksum ===
( cd "${IMG_DIR}" && sha256sum "${IMAGE_NAME}" > "${IMAGE_NAME}.sha256" )
log_success "Checksum: ${IMAGE_NAME}.sha256"

# === 7. Compression (optional) ===
if [ "${COMPRESS}" = "1" ]; then
    log_info "Compressing the image (xz)..."
    xz -f -T0 "${IMAGE_PATH}"
    log_success "Compressed image: ${IMAGE_PATH}.xz"
    log_info "Write: xzcat ${IMAGE_PATH}.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync"
else
    log_info "Write: sudo dd if=${IMAGE_NAME} of=/dev/sdX bs=4M status=progress conv=fsync"
fi

log_info ""
log_info "Boot: DIP switches all down (SNFI -> SD), card in the slot, console 115200 8n1."
log_info "BootROM -> BL2 (bl2 partition) -> FIP (fip partition: BL31 + BL33) -> UEFI."
log_success "Image ready: output/images/${IMAGE_NAME}"
