#!/bin/bash
# scripts/fetch.sh — загрузка компонента ровно на запиненном коммите.
#
#   fetch.sh atf | edk2
#
# Настройки — в configs/<name>-source.conf (REPO, BRANCH, COMMIT). История
# неглубокая: запрашивается только нужный коммит, поэтому не скачиваются
# гигабайты истории. Повторный запуск ничего не качает, если коммит уже есть;
# при смене пина в конфиге дерево переключается на новый коммит.
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf|edk2) ;;
    *) log_error "использование: $0 atf|edk2" ;;
esac

check_command git
load_source_config "${COMP}"

log_info "${COMP}: ${REPO}"
log_info "  коммит:     ${COMMIT}"
log_info "  каталог:    ${DEST}"

if [ -d "${DEST}/.git" ]; then
    cd "${DEST}"
    git remote set-url origin "${REPO}"
else
    rm -rf "${DEST}"
    log_info "Клонирование..."
    mkdir -p "${DEST}"
    cd "${DEST}"
    git init --quiet
    git remote add origin "${REPO}"
fi

if ! git cat-file -e "${COMMIT}^{commit}" 2>/dev/null; then
    log_info "Загрузка коммита..."
    # GitHub отдаёт произвольный коммит напрямую. Сервер без такой возможности
    # ответит ошибкой — тогда берём кончик ветки (пин должен им быть).
    if ! out="$(git fetch --depth 1 origin "${COMMIT}" 2>&1)"; then
        log_warning "Сервер не отдаёт коммит по хешу, загружается ветка ${BRANCH}"
        git fetch --depth 1 origin "${BRANCH}"
    else
        echo "${out}" | tail -3
    fi
fi
git checkout --quiet --detach "${COMMIT}"

if [ "${COMP}" = "edk2" ] && [ -n "${EDK2_SUBMODULES}" ]; then
    log_info "Субмодули:"
    for sm in ${EDK2_SUBMODULES}; do
        log_info "  ${sm}"
    done
    # Без --depth: запиненные коммиты субмодулей старые, в неглубоком клоне
    # ветки по умолчанию их нет.
    git submodule update --init --quiet ${EDK2_SUBMODULES}
fi

log_info "Готово: ${COMP} @ $(git rev-parse --short HEAD) ($(git log -1 --format=%cd --date=short))"
