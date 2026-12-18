#!/bin/bash
# scripts/build-atf.sh — сборка TF-A для BPI-R4 (MT7988): BL2 + BL31 + FIP.
#
# Работает внутри контейнера сборки (make atf-build). Результат:
#   output/atf/bl2-<boot>-<ram>-uefi.img   — BL2 (пишется в раздел bl2)
#   output/atf/fip-<boot>-<ram>-uefi.bin   — FIP: BL31 + BL33 = EDK2
#
# Параметры (через env):
#   RAM      = 4g | 8g                          (по умолчанию: 8g)
#   BOOT     = sdmmc | spim-nand | emmc | nor   (по умолчанию: sdmmc; проверен
#              только sdmmc — остальные варианты BL2 в проекте не отлаживались)
#   BL33     = edk2 | <путь к файлу>            (по умолчанию: edk2 =
#              output/edk2/BL33_AP_UEFI.Fv из make edk2-build)
#   COMPRESS = 0 | 1                            (xz для BL31/BL33 внутри FIP)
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
    *)  log_error "RAM должен быть 4g или 8g (получено: ${RAM})" ;;
esac

case "${BOOT}" in
    sdmmc|spim-nand|emmc|nor) ;;
    *)  log_error "BOOT должен быть sdmmc, spim-nand, emmc или nor (получено: ${BOOT})" ;;
esac

case "${BL33}" in
    edk2) BL33_FILE="${OUTPUT_DIR}/edk2/BL33_AP_UEFI.Fv" ;;
    /*)    BL33_FILE="${BL33}" ;;
    *)    log_error "BL33 = edk2 или абсолютный путь к файлу BL33 (получено: ${BL33})" ;;
esac

[ -d "${ATF_SRC_DIR}/.git" ] || log_error "Исходники ATF не загружены. Выполните: make atf-fetch"
check_cross_gcc

[ -f "${BL33_FILE}" ] || log_error "BL33 не найден: ${BL33_FILE}. Для EDK2 выполните: make edk2-build"

# === 1. Очистка предыдущей сборки ===
cd "${ATF_SRC_DIR}"
log_info "Очистка предыдущей сборки (BOOT_DEVICE=${BOOT})..."
make -f Makefile PLAT=mt7988 BOOT_DEVICE="${BOOT}" clean >/dev/null 2>&1 || true
rm -f uefi-bl33.Fv

# === 2. BL33 в каталоге ATF ===
# BL33 должен лежать внутри дерева: путь попадает в FIP-метаданные как имя.
cp "${BL33_FILE}" uefi-bl33.Fv
BL33_SIZE=$(stat -c%s uefi-bl33.Fv)
log_info "BL33: ${BL33_FILE} (${BL33_SIZE} байт)"

# === 3. Флаги сборки ===
local_extra=""
[ "${DDR4_4BG_MODE}" -eq 1 ] && local_extra="${local_extra} DDR4_4BG_MODE=1"
[ "${COMPRESS}" = "1" ] && local_extra="${local_extra} FIP_COMPRESS=1"

# Строка видна в UART: NOTICE:  BL2: v2.14.0(release):<BUILD_STRING>
BUILD_STRING="bpi-r4-uefi-${BOOT}-${RAM}-$(git rev-parse --short HEAD)"

# === 4. Сборка ===
log_info "Сборка ATF (BL2 + BL31 + FIP)..."
log_info "  Платформа:   mt7988"
log_info "  Загрузка с:  ${BOOT}"
log_info "  Память:      DDR4 ${RAM} (DDR4_4BG_MODE=${DDR4_4BG_MODE})"
log_info "  Сжатие FIP:  ${COMPRESS}"
log_info "  Строка:      ${BUILD_STRING}"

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

# === 5. Результаты ===
SUFFIX="${BOOT}-${RAM}-uefi"
[ -f build/mt7988/release/bl2.img ] || log_error "bl2.img не собрался"
[ -f build/mt7988/release/fip.bin ] || log_error "fip.bin не собрался"

mkdir -p "${OUT_DIR}"
cp build/mt7988/release/bl2.img "${OUT_DIR}/bl2-${SUFFIX}.img"
cp build/mt7988/release/fip.bin "${OUT_DIR}/fip-${SUFFIX}.bin"
log_success "bl2-${SUFFIX}.img → output/atf/"
log_success "fip-${SUFFIX}.bin → output/atf/"

# === 6. Проверка размеров под разметку SD (scripts/create-sd-image.sh) ===
BL2_SIZE=$(stat -c%s "${OUT_DIR}/bl2-${SUFFIX}.img")
FIP_SIZE=$(stat -c%s "${OUT_DIR}/fip-${SUFFIX}.bin")
BL2_MAX=$(( (8191 - 34 + 1) * 512 ))      # раздел bl2: сектора 34..8191
FIP_MAX=$(( 32768 * 512 ))                # раздел fip: 16 МиБ

log_info "Размеры: bl2 ${BL2_SIZE} (макс. ${BL2_MAX}), fip ${FIP_SIZE} (макс. ${FIP_MAX})"
if [ "${BL2_SIZE}" -gt "${BL2_MAX}" ]; then
    log_error "bl2.img не помещается в раздел bl2 на SD-карте"
fi
if [ "${FIP_SIZE}" -gt "${FIP_MAX}" ]; then
    log_error "fip.bin не помещается в раздел fip (16 МиБ). Уменьшите EDK2 или включите COMPRESS=1"
fi
if [ "${BL33_SIZE}" -gt $(( 2 * 1024 * 1024 )) ]; then
    log_warning "BL33 больше 2 МиБ: FIP работает только с BL2 из этого проекта (patches/atf снимает лимит)"
fi

log_info "=== ATF ==="
log_info "  ATF:           $(git rev-parse --short HEAD)"
log_info "  BOOT_DEVICE:   ${BOOT}"
log_info "  RAM:           ${RAM} (DDR4_4BG_MODE=${DDR4_4BG_MODE})"
log_info "  BUILD_STRING:  ${BUILD_STRING}"
log_success "Сборка ATF завершена (${SUFFIX})"
