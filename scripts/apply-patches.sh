#!/bin/bash
# scripts/apply-patches.sh - apply patches/<comp>/series to the component tree.
#
#   apply-patches.sh atf|edk2
#
# Idempotent: patches that are already applied are skipped. Order and
# contents come from the series file (.patch files in the directory that
# are not listed in series are not applied).
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf)  apply_patch_series atf "${ATF_SRC_DIR}" ;;
    edk2) apply_patch_series edk2 "${EDK2_SRC_DIR}" ;;
    *)    log_error "usage: $0 atf|edk2" ;;
esac
