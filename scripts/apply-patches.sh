#!/bin/bash
# scripts/apply-patches.sh — применить patches/<comp>/series к дереву компонента.
#
#   apply-patches.sh atf|edk2
#
# Идемпотентно: уже применённые патчи пропускаются. Порядок и состав —
# в файле series (файлы .patch в каталоге, не перечисленные в series,
# не применяются).
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf)  apply_patch_series atf "${ATF_SRC_DIR}" ;;
    edk2) apply_patch_series edk2 "${EDK2_SRC_DIR}" ;;
    *)    log_error "использование: $0 atf|edk2" ;;
esac
