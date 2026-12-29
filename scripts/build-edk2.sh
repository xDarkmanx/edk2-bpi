#!/bin/bash
# scripts/build-edk2.sh - build EDK2 (BL33) for the BPI-R4 (MT7988).
#
# Runs inside the build container (make edk2-build). Results:
#   output/edk2/BL33_AP_UEFI.Fv   - BL33 that build-atf.sh puts into the FIP
#   output/edk2/build-<mode>.log  - full build log
#
# Parameters (via env):
#   EDK2_BUILD = DEBUG | RELEASE   (default: DEBUG - verbose log on UART)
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

[ -d "${EDK2_SRC_DIR}/MdePkg" ] || log_error "EDK2 tree is not fetched. Run: make edk2-fetch"
[ -f "${PLATFORM_DSC}" ] || log_error "Platform not found: ${PLATFORM_DSC}"
check_cross_gcc
mkdir -p "${OUT_DIR}"

# The build runs with WORKSPACE = the EDK2 tree: Build/ and Conf/ appear there
# (both are ignored by git). Our packages are added through PACKAGES_PATH.
cd "${EDK2_SRC_DIR}"

export GCC_AARCH64_PREFIX="aarch64-linux-gnu-"
export CLANG38_AARCH64_PREFIX="aarch64-linux-gnu-"
export PACKAGES_PATH="${EDK2_PLATFORM_DIR}:${EDK2_SRC_DIR}"

# EDK2 matches paths against WORKSPACE and PACKAGES_PATH by plain string prefix
# (mws.getWs/relpath, build.py NormFile). A directory whose name starts with the
# name of another one ("edk2" and "edk2-platforms") is mistaken for a subdirectory
# of it and the build fails with "File/directory not found in workspace".
for a in "${EDK2_SRC_DIR}" ${PACKAGES_PATH//:/ }; do
    for b in "${EDK2_SRC_DIR}" ${PACKAGES_PATH//:/ }; do
        if [ "${a}" != "${b}" ] && [[ "${b}/" == "${a}/"* ]]; then
            log_error "path prefix collision: ${b} starts with ${a}; EDK2 would look for it inside ${a}. Rename the directory"
        fi
    done
done
export WORKSPACE="${EDK2_SRC_DIR}"

log_info "Building EDK2 for the BPI-R4..."
log_info "  DSC:       ${PLATFORM_DSC}"
log_info "  Mode:      ${EDK2_BUILD}"
log_info "  Toolchain: ${TOOLCHAIN} ($(aarch64-linux-gnu-gcc -dumpversion))"
log_info "  EDK2:      $(git rev-parse --short HEAD)$(git status --porcelain | grep -q . && echo ' + project patches')"
log_info "  Log:       ${LOG_FILE}"

# === 1. BaseTools ===
# Rebuilt every time: the tree may hold tools built on another host (another
# glibc) that do not run in this container.
log_info "Building BaseTools..."
BT_LOG="${OUT_DIR}/basetools.log"
make -C BaseTools clean >/dev/null 2>&1 || true
if ! make -C BaseTools -j"$(nproc)" > "${BT_LOG}" 2>&1; then
    tail -30 "${BT_LOG}"
    log_error "BaseTools build failed. Full log: ${BT_LOG}"
fi
log_success "BaseTools built"

# === 2. Configuration ===
# Conf/BuildEnv.sh caches EDK_TOOLS_PATH from the previous run; after the tree
# moved (edk2 -> edk2-core) it pointed into the old directory and edksetup.sh
# failed on "cannot stat .../BaseTools/Conf/build_rule.template". Start clean.
rm -f Conf/BuildEnv.sh
unset EDK_TOOLS_PATH
source edksetup.sh --reconfig >/dev/null
[ -n "${EDK_TOOLS_PATH}" ] || log_error "edksetup.sh did not find BaseTools (EDK_TOOLS_PATH is empty)"

# === 2b. Stale device tree ===
# The DTB rule of EDK2 depends on the .dts of the board only, not on the
# .dtsi files it includes: an incremental build keeps the old DTB when only
# a .dtsi changed (23.12.2026: the sram node of the ethernet reached the
# board one build late). Drop the compiled DTBs when a source is newer: the
# DTB of the board and the overlays of "Board Options".
DTS_DIR="${EDK2_PLATFORM_DIR}/Platform/BananaPi/BPI-R4/DeviceTree"
DTB_BUILD="${EDK2_SRC_DIR}/Build/${PLATFORM_NAME}/${EDK2_BUILD}_${TOOLCHAIN}/AARCH64/Platform/BananaPi/BPI-R4/DeviceTree"
DTB_GLOB="${DTB_BUILD}/BpiR4/OUTPUT/*.dtb ${DTB_BUILD}/overlays/*/OUTPUT/*.dtb"
for dtb in ${DTB_GLOB}; do
    [ -f "${dtb}" ] || continue
    if find "${DTS_DIR}" -newer "${dtb}" | grep -q .; then
        rm -f "${dtb}"
        log_info "Device tree sources are newer than ${dtb##*/}, it is built again"
    fi
done

# === 3. Platform build ===
log_info "Building platform ${PLATFORM_NAME} (takes a few minutes)..."
if ! build \
    -n "$(nproc)" \
    -a AARCH64 \
    -t "${TOOLCHAIN}" \
    -p "${PLATFORM_DSC}" \
    -b "${EDK2_BUILD}" \
    2>&1 | tee "${LOG_FILE}" | tail -60; then
    echo ""
    log_error "EDK2 build failed. See the errors above; full log: ${LOG_FILE}"
fi

# === 4. Artifacts ===
BUILD_FV="${EDK2_SRC_DIR}/Build/${PLATFORM_NAME}/${EDK2_BUILD}_${TOOLCHAIN}/FV"
FV_FILE="${BUILD_FV}/BL33_AP_UEFI.Fv"
[ -f "${FV_FILE}" ] || log_error "BL33_AP_UEFI.Fv not found in ${BUILD_FV}. See log: ${LOG_FILE}"

cp "${FV_FILE}" "${OUT_DIR}/BL33_AP_UEFI.Fv"
[ -f "${BUILD_FV}/BL33_AP_UEFI.map" ] && cp "${BUILD_FV}/BL33_AP_UEFI.map" "${OUT_DIR}/BL33_AP_UEFI.map"

# The device tree must not be older than its sources (see 2b)
for dtb in ${DTB_GLOB}; do
    [ -f "${dtb}" ] || log_error "DTB of the device tree not found under ${EDK2_SRC_DIR}/Build/${PLATFORM_NAME}"
    if find "${DTS_DIR}" -newer "${dtb}" | grep -q .; then
        log_error "DTB ${dtb} is older than the device tree sources"
    fi
done

FV_SIZE=$(stat -c%s "${OUT_DIR}/BL33_AP_UEFI.Fv")
FV_MAX=$(( 16 * 1024 * 1024 ))

log_info "=== EDK2 build summary ==="
log_info "  Mode:   ${EDK2_BUILD}"
log_info "  FV:     ${OUT_DIR}/BL33_AP_UEFI.Fv"
log_info "  Size:   ${FV_SIZE} bytes ($(awk "BEGIN{printf \"%.2f\", ${FV_SIZE}/1048576}") MiB)"
[ -f "${OUT_DIR}/BL33_AP_UEFI.map" ] && log_info "  Map:    ${OUT_DIR}/BL33_AP_UEFI.map"

if [ "${FV_SIZE}" -gt "${FV_MAX}" ]; then
    log_error "FV is larger than 16 MiB - it will not fit as BL33 even with the BL2 patch of this project"
fi
if [ "${FV_SIZE}" -gt $(( 2 * 1024 * 1024 )) ]; then
    log_warning "FV is larger than 2 MiB: works only with the BL2 from this project (patches/atf lifts the 2 MiB limit)"
fi

log_success "EDK2 build done!"
