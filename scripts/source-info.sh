#!/bin/bash
# scripts/source-info.sh - which commit of a component is checked out and
# what has been done to it.
#
#   source-info.sh atf|edk2
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf|edk2) ;;
    *) log_error "usage: $0 atf|edk2" ;;
esac

load_source_config "${COMP}"

echo "${COMP}:"
echo "  expected:  ${COMMIT} (${REPO#,https://})"
if [ ! -d "${DEST}/.git" ]; then
    echo "  state:     not fetched - make ${COMP}-fetch"
    exit 0
fi

cd "${DEST}"
HEAD_SHA="$(git rev-parse HEAD)"
if [ "${HEAD_SHA}" = "${COMMIT}" ]; then
    echo "  fetched:   ${HEAD_SHA}"
else
    echo "  fetched:   ${HEAD_SHA}  <- does NOT match the pin, run: make ${COMP}-fetch"
fi
echo "  date:      $(git log -1 --format=%cd --date=short)"
echo "  subject:   $(git log -1 --format=%s)"

DIRTY="$(git status --porcelain | wc -l)"
if [ "${DIRTY}" -eq 0 ]; then
    echo "  patches:   clean tree (patches not applied)"
else
    echo "  patches:   tree modified (${DIRTY} entries in git status)"
    git status --porcelain | head -20
fi
