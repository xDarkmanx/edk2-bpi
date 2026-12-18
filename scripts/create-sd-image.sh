#!/bin/bash
# scripts/create-sd-image.sh — образ SD-карты с UEFI для BPI-R4.
#
# GPT + bl2 + fip (BL31 + EDK2) + ESP. Работает без root и без loop-устройств:
# только файл образа, sgdisk, dd, mkfs.vfat. Запускается внутри контейнера
# сборки (make create-sd-image / make uefi-image).
#
# Параметры (через env):
#   RAM       = 4g | 8g                 (по умолчанию: 8g)
#   ESP_MB    = размер раздела ESP, МиБ (по умолчанию: 512; туда должны
#               поместиться GRUB, ядро, initrd и DTB)
#   IMAGE_MB  = размер образа, МиБ      (по умолчанию: auto = ESP_MB + 24;
#               явное значение должно вмещать ESP, иначе ошибка)
#   COMPRESS  = 0 | 1                   (сжать готовый образ в .xz)
#
# Разметка (сектора по 512 байт; bl2/env/factory на местах разметки BananaPi):
#   1  bl2         34     .. 8191    атрибут 2 (его ищет BootROM)
#   2  u-boot-env  8192   .. 9215    (зарезервировано, не используется)
#   3  factory     9216   .. 13311   (зарезервировано, не используется)
#   4  fip         13312  .. 46079   16 МиБ вместо 2 МиБ: EDK2 в 2 МиБ не влезает
#   5  ESP         47104  .. +ESP_MB FAT32
#
# Необязательное содержимое ESP: каталог esp/ в корне проекта (файлы и
# каталоги копируются в раздел как есть, например EFI/BOOT/BOOTAA64.EFI).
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
    *) log_error "RAM должен быть 4g или 8g (получено: ${RAM})" ;;
esac
case "${ESP_MB}" in
    ''|*[!0-9]*) log_error "ESP_MB должен быть целым числом (получено: ${ESP_MB})" ;;
esac

# ESP начинается с сектора 47104 (23 МиБ). Хвост образа: конец раздела + таблица GPT.
ESP_START_MB=23
IMAGE_TAIL_MB=1
if [ "${IMAGE_MB}" = "auto" ]; then
    IMAGE_MB=$(( ESP_START_MB + ESP_MB + IMAGE_TAIL_MB ))
else
    case "${IMAGE_MB}" in
        ''|*[!0-9]*) log_error "IMAGE_MB должен быть числом или auto (получено: ${IMAGE_MB})" ;;
    esac
    if [ "${IMAGE_MB}" -lt $(( ESP_START_MB + ESP_MB + IMAGE_TAIL_MB )) ]; then
        log_error "IMAGE_MB=${IMAGE_MB} слишком мал для ESP_MB=${ESP_MB}: нужно не меньше $(( ESP_START_MB + ESP_MB + IMAGE_TAIL_MB )) (или задайте IMAGE_MB=auto)"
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
    log_error "BL2 или FIP не найдены (${SUFFIX}). Выполните: make atf-build RAM=${RAM}"
fi

mkdir -p "${IMG_DIR}"

IMAGE_NAME="bpi-r4-${SUFFIX}-$(date +%Y%m%d-%H%M).img"
IMAGE_PATH="${IMG_DIR}/${IMAGE_NAME}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

log_info "Создание образа SD с UEFI для BPI-R4..."
log_info "  BL2:       ${BL2_FILE} ($(stat -c%s "${BL2_FILE}") байт)"
log_info "  FIP:       ${FIP_FILE} ($(stat -c%s "${FIP_FILE}") байт)"
log_info "  Образ:     ${IMAGE_PATH} (${IMAGE_MB} МиБ)"

# === 1. Файл образа ===
log_info "1. Создание файла образа..."
dd if=/dev/zero of="${IMAGE_PATH}" bs=1M count="${IMAGE_MB}" status=none

# === 2. Разметка GPT ===
log_info "2. Разметка GPT..."
sgdisk -o "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 1:34:8191     -A 1:set:2  -t 1:8300 -c 1:"bl2"        "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 2:8192:9215   -A 2:set:63 -t 2:8300 -c 2:"u-boot-env" "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 3:9216:13311  -A 3:set:63 -t 3:8300 -c 3:"factory"    "${IMAGE_PATH}" >/dev/null
sgdisk -a 1 -n 4:13312:46079 -A 4:set:63 -t 4:8300 -c 4:"fip"        "${IMAGE_PATH}" >/dev/null
sgdisk -n 5:47104:+${ESP_MB}M            -t 5:EF00 -c 5:"ESP"        "${IMAGE_PATH}" >/dev/null

# === 3. Запись BL2 и FIP по смещениям разделов ===
log_info "3. Запись BL2 (сектор 34) и FIP (сектор 13312)..."
dd if="${BL2_FILE}" of="${IMAGE_PATH}" bs=512 seek=34 conv=notrunc status=none
dd if="${FIP_FILE}" of="${IMAGE_PATH}" bs=512 seek=13312 conv=notrunc status=none

# === 4. ESP: отдельный FAT-образ, затем вставка по смещению раздела ===
log_info "4. Создание ESP (FAT32, ${ESP_MB} МиБ)..."
ESP_START=$(sgdisk -i 5 "${IMAGE_PATH}" | awk '/^First sector/ {print $3}')
[ -n "${ESP_START}" ] || log_error "Не удалось определить начало раздела ESP"
log_info "   ESP начинается с сектора ${ESP_START}"

ESP_IMG="${TMP_DIR}/esp.img"
mkfs.vfat -C -F 32 -n "BPI_UEFI" "${ESP_IMG}" $(( ESP_MB * 1024 )) >/dev/null

if [ -d "${PROJECT_DIR}/esp" ] && [ -n "$(ls -A "${PROJECT_DIR}/esp" 2>/dev/null)" ]; then
    log_info "   Копирование файлов из esp/ в раздел ESP..."
    check_command mcopy
    mcopy -s -i "${ESP_IMG}" "${PROJECT_DIR}/esp/"* ::
fi

dd if="${ESP_IMG}" of="${IMAGE_PATH}" bs=512 seek="${ESP_START}" conv=notrunc status=none

# === 5. Проверка ===
log_info "5. Проверка разметки..."
echo
sgdisk -p "${IMAGE_PATH}"
echo

# === 6. Контрольная сумма ===
( cd "${IMG_DIR}" && sha256sum "${IMAGE_NAME}" > "${IMAGE_NAME}.sha256" )
log_success "Контрольная сумма: ${IMAGE_NAME}.sha256"

# === 7. Сжатие (опционально) ===
if [ "${COMPRESS}" = "1" ]; then
    log_info "Сжатие образа (xz)..."
    xz -f -T0 "${IMAGE_PATH}"
    log_success "Сжатый образ: ${IMAGE_PATH}.xz"
    log_info "Запись: xzcat ${IMAGE_PATH}.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync"
else
    log_info "Запись: sudo dd if=${IMAGE_NAME} of=/dev/sdX bs=4M status=progress conv=fsync"
fi

log_info ""
log_info "Загрузка: DIP «все вниз» (SNFI → SD), карта в слот, консоль 115200 8n1."
log_info "BootROM → BL2 (раздел bl2) → FIP (раздел fip: BL31 + BL33) → UEFI."
log_success "Образ готов: output/images/${IMAGE_NAME}"
