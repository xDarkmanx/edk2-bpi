#!/bin/bash
# scripts/source-info.sh — какой коммит компонента загружен и что с ним стало.
#
#   source-info.sh atf|edk2
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf|edk2) ;;
    *) log_error "использование: $0 atf|edk2" ;;
esac

load_source_config "${COMP}"

echo "${COMP}:"
echo "  ожидается:  ${COMMIT} (${REPO#,https://})"
if [ ! -d "${DEST}/.git" ]; then
    echo "  состояние:  не загружен — make ${COMP}-fetch"
    exit 0
fi

cd "${DEST}"
HEAD_SHA="$(git rev-parse HEAD)"
if [ "${HEAD_SHA}" = "${COMMIT}" ]; then
    echo "  загружен:   ${HEAD_SHA}"
else
    echo "  загружен:   ${HEAD_SHA}  ← НЕ совпадает с пином, выполните: make ${COMP}-fetch"
fi
echo "  дата:       $(git log -1 --format=%cd --date=short)"
echo "  тема:       $(git log -1 --format=%s)"

DIRTY="$(git status --porcelain | wc -l)"
if [ "${DIRTY}" -eq 0 ]; then
    echo "  патчи:      дерево чистое (патчи не применены)"
else
    echo "  патчи:      дерево изменено (${DIRTY} записей в git status)"
    git status --porcelain | head -20
fi
