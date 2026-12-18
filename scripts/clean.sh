#!/bin/bash
# scripts/clean.sh — полный сброс дерева компонента к запиненному коммиту:
# снимает патчи, результаты сборки (включая BaseTools EDK2) и мусор.
#
#   clean.sh atf|edk2
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf)  reset_source_tree "${ATF_SRC_DIR}" ;;
    edk2) reset_source_tree "${EDK2_SRC_DIR}" ;;
    *)    log_error "использование: $0 atf|edk2" ;;
esac

# Сборочные каталоги в output/ не трогаем: там лежат артефакты других шагов
