#!/bin/bash
# scripts/build-edk2.sh — сборка EDK2 (BL33) для BPI-R4 (MT7988).
#
# Работает внутри контейнера сборки (make edk2-build). Результат:
#   output/edk2/BL33_AP_UEFI.Fv   — BL33, который build-atf.sh кладёт в FIP
#   output/edk2/build-<mode>.log  — полный лог
#
# Параметры (через env):
#   EDK2_BUILD = DEBUG | RELEASE   (по умолчанию: DEBUG — подробный лог в UART)
set -e
set -o pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

EDK2_BUILD="${EDK2_BUILD:-DEBUG}"
PLATFORM_DSC="${EDK2_PLATFORM_DIR}/Platform/BananaPi/BPI-R4/BPI_R4.dsc"
PLATFORM_NAME="BPI_R4"
TOOLCHAIN="GCC"
OUT_DIR="${OUTPUT_DIR}/edk2"
LOG_FILE="${OUT_DIR}/build-${EDK2_BUILD}.log"

[ -d "${EDK2_SRC_DIR}/MdePkg" ] || log_error "Дерево EDK2 не загружено. Выполните: make edk2-fetch"
[ -f "${PLATFORM_DSC}" ] || log_error "Платформа не найдена: ${PLATFORM_DSC}"
check_cross_gcc
mkdir -p "${OUT_DIR}"

# Сборка идёт с WORKSPACE = дерево edk2: там же появляются Build/ и Conf/
# (оба игнорируются git). Наши пакеты добавляются через PACKAGES_PATH.
cd "${EDK2_SRC_DIR}"

export GCC_AARCH64_PREFIX="aarch64-linux-gnu-"
export CLANG38_AARCH64_PREFIX="aarch64-linux-gnu-"
export PACKAGES_PATH="${EDK2_PLATFORM_DIR}:${EDK2_SRC_DIR}"
export WORKSPACE="${EDK2_SRC_DIR}"

log_info "Сборка EDK2 для BPI-R4..."
log_info "  DSC:       ${PLATFORM_DSC}"
log_info "  Режим:     ${EDK2_BUILD}"
log_info "  Тулчейн:   ${TOOLCHAIN} ($(aarch64-linux-gnu-gcc -dumpversion))"
log_info "  EDK2:      $(git rev-parse --short HEAD)$(git status --porcelain | grep -q . && echo ' + патчи проекта')"
log_info "  Лог:       ${LOG_FILE}"

# === 1. BaseTools ===
# Пересобираем всегда: в дереве могут лежать инструменты, собранные на другом
# хосте (другая glibc), которые не запустятся в контейнере.
log_info "Сборка BaseTools..."
BT_LOG="${OUT_DIR}/basetools.log"
make -C BaseTools clean >/dev/null 2>&1 || true
if ! make -C BaseTools -j"$(nproc)" > "${BT_LOG}" 2>&1; then
    tail -30 "${BT_LOG}"
    log_error "Сборка BaseTools не удалась. Полный лог: ${BT_LOG}"
fi
log_success "BaseTools собраны"

# === 2. Конфигурация ===
source edksetup.sh --reconfig >/dev/null
[ -n "${EDK_TOOLS_PATH}" ] || log_error "edksetup.sh не нашёл BaseTools (EDK_TOOLS_PATH пуст)"

# === 3. Сборка платформы ===
log_info "Сборка платформы ${PLATFORM_NAME} (это несколько минут)..."
if ! build \
    -n "$(nproc)" \
    -a AARCH64 \
    -t "${TOOLCHAIN}" \
    -p "${PLATFORM_DSC}" \
    -b "${EDK2_BUILD}" \
    2>&1 | tee "${LOG_FILE}" | tail -60; then
    echo ""
    log_error "Сборка EDK2 не удалась. Ошибки выше; полный лог: ${LOG_FILE}"
fi

# === 4. Артефакты ===
BUILD_FV="${EDK2_SRC_DIR}/Build/${PLATFORM_NAME}/${EDK2_BUILD}_${TOOLCHAIN}/FV"
FV_FILE="${BUILD_FV}/BL33_AP_UEFI.Fv"
[ -f "${FV_FILE}" ] || log_error "BL33_AP_UEFI.Fv не найден в ${BUILD_FV}. Смотрите лог: ${LOG_FILE}"

cp "${FV_FILE}" "${OUT_DIR}/BL33_AP_UEFI.Fv"
[ -f "${BUILD_FV}/BL33_AP_UEFI.map" ] && cp "${BUILD_FV}/BL33_AP_UEFI.map" "${OUT_DIR}/BL33_AP_UEFI.map"

FV_SIZE=$(stat -c%s "${OUT_DIR}/BL33_AP_UEFI.Fv")
FV_MAX=$(( 16 * 1024 * 1024 ))

log_info "=== Информация о сборке EDK2 ==="
log_info "  Режим:   ${EDK2_BUILD}"
log_info "  FV:      ${OUT_DIR}/BL33_AP_UEFI.Fv"
log_info "  Размер:  ${FV_SIZE} байт ($(awk "BEGIN{printf \"%.2f\", ${FV_SIZE}/1048576}") МиБ)"
[ -f "${OUT_DIR}/BL33_AP_UEFI.map" ] && log_info "  Карта:   ${OUT_DIR}/BL33_AP_UEFI.map"

if [ "${FV_SIZE}" -gt "${FV_MAX}" ]; then
    log_error "FV больше 16 МиБ — не поместится в BL33 даже с патчем BL2 из этого проекта"
fi
if [ "${FV_SIZE}" -gt $(( 2 * 1024 * 1024 )) ]; then
    log_warning "FV больше 2 МиБ: работает только с BL2 из этого проекта (patches/atf снимает лимит 2 МиБ)"
fi

log_success "Сборка EDK2 завершена!"
