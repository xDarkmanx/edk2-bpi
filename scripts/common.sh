#!/bin/bash
# scripts/common.sh — общие пути и функции для скриптов проекта.
#
# Скрипты запускаются в двух местах: на хосте (загрузка исходников, работа с
# патчами) и в контейнере сборки (компиляция). Корень проекта определяется по
# расположению самого скрипта, поэтому переменные окружения не обязательны.
#
# PROJECT_DIR — корень проекта. Не «WORKSPACE»: это имя EDK2 использует для
# своего дерева, и build-edk2.sh экспортирует его с другим значением.
set -e

export PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export OUTPUT_DIR="${PROJECT_DIR}/output"
export SCRIPTS_DIR="${PROJECT_DIR}/scripts"
export SOURCES_DIR="${PROJECT_DIR}/sources"
export PATCHES_DIR="${PROJECT_DIR}/patches"
export ATF_SRC_DIR="${SOURCES_DIR}/atf"
export EDK2_SRC_DIR="${SOURCES_DIR}/edk2"
# Платформа EDK2 лежит в проекте, а не клонируется
export EDK2_PLATFORM_DIR="${PROJECT_DIR}/edk2-mediatek"

mkdir -p "${OUTPUT_DIR}"/{atf,edk2,images,logs} "${SOURCES_DIR}"

# Цвета вывода
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

log_info()    { echo -e "${BLUE}[INFO]${NC} $*"; }
log_success() { echo -e "${GREEN}[SUCCESS]${NC} $*"; }
log_warning() { echo -e "${YELLOW}[WARNING]${NC} $*"; }
log_error()   { echo -e "${RED}[ERROR]${NC} $*" >&2; exit 1; }

check_command() {
    if ! command -v "$1" >/dev/null 2>&1; then
        log_error "Требуется утилита: $1"
    fi
}

check_cross_gcc() {
    if ! command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
        log_error "Нет кросс-компилятора aarch64-linux-gnu-gcc. Сборка идёт в контейнере: make docker-build"
    fi
    log_info "Кросс-компилятор: $(aarch64-linux-gnu-gcc --version | head -1)"
}

# Прочитать настройки компонента из configs/<name>-source.conf в переменные
# REPO, BRANCH, COMMIT, DEST. Коммит — это то, что проверяется; ветка только
# подсказывает, откуда коммит пришёл.
#   load_source_config atf|edk2
load_source_config() {
    local comp="$1"
    local conf="${PROJECT_DIR}/configs/${comp}-source.conf"
    [ -f "${conf}" ] || log_error "Нет конфига источника: ${conf}"
    local upper
    upper="$(echo "${comp}" | tr '[:lower:]' '[:upper:]')"
    # shellcheck source=/dev/null
    source "${conf}"
    local v_repo="${upper}_REPO" v_branch="${upper}_BRANCH" v_commit="${upper}_COMMIT"
    REPO="${!v_repo}"
    BRANCH="${!v_branch}"
    COMMIT="${!v_commit}"
    DEST="${SOURCES_DIR}/${comp}"
    [ -n "${REPO}" ] && [ -n "${COMMIT}" ] || log_error "В ${conf} должны быть заданы ${upper}_REPO и ${upper}_COMMIT"
}

# Применить patches/<comp>/series к дереву компонента (patch -p1 из корня
# дерева). Идемпотентно: уже применённый патч (обратная проба без записи
# проходит) пропускается, поэтому повторный запуск безопасен.
#   apply_patch_series atf|edk2
apply_patch_series() {
    local comp="$1"
    local tree="$2"
    local pdir="${PATCHES_DIR}/${comp}"
    local series="${pdir}/series"

    [ -d "${tree}/.git" ] || log_error "Исходники ${comp} не загружены. Выполните: make ${comp}-fetch"
    if [ ! -f "${series}" ]; then
        log_warning "Нет ${series} — патчи ${comp} не применяются"
        return 0
    fi

    local total=0 applied=0 line name file log
    cd "${tree}"
    while IFS= read -r line || [ -n "${line}" ]; do
        line="$(echo "${line}" | sed 's/#.*//' | xargs)"
        [ -z "${line}" ] && continue
        file="${pdir}/${line}"
        [ -f "${file}" ] || log_error "Патч из series не найден: ${line}"
        total=$((total + 1))
        name="$(basename "${file}")"
        log_info "Патч: ${name}"
        # Сначала «уже применён?»: прямая попытка через --forward на применённом
        # патче сыплет «Reversed patch detected» и оставляет .rej-файлы в дереве.
        if patch --strip=1 --reverse --dry-run --quiet --input="${file}" >/dev/null 2>&1; then
            log_info "  уже применён"
            applied=$((applied + 1))
        elif log="$(patch --strip=1 --forward --quiet --input="${file}" 2>&1)"; then
            log_success "  применён"
            applied=$((applied + 1))
        else
            echo "${log}"
            log_error "  не удалось применить ${name}"
        fi
    done < "${series}"
    log_info "Патчи ${comp}: применено ${applied} из ${total}"
}

# Полный сброс дерева компонента к запиненному коммиту: снимает патчи,
# результаты сборки и мусор (.rej/.orig).
#   reset_source_tree atf|edk2
reset_source_tree() {
    local tree="$1"
    if [ ! -d "${tree}/.git" ]; then
        log_warning "Дерево ${tree} не загружено — нечего очищать"
        return 0
    fi
    cd "${tree}"
    git reset --hard --quiet HEAD
    git clean --force -d -x --quiet
    log_success "Дерево сброшено к $(git rev-parse --short HEAD) (патчи и результаты сборки сняты)"
}
