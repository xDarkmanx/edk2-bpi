#!/bin/bash
# scripts/fetch.sh - fetch a component at exactly the pinned commit.
#
#   fetch.sh atf | edk2
#
# Settings come from configs/<name>-source.conf (REPO, BRANCH, COMMIT). The
# history is shallow: only the needed commit is requested, so gigabytes of
# history are not downloaded. Re-running downloads nothing when the commit is
# already there; when the pin in the config changes, the tree is switched to
# the new commit.
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

COMP="${1:-}"
case "${COMP}" in
    atf|edk2) ;;
    *) log_error "usage: $0 atf|edk2" ;;
esac

check_command git
load_source_config "${COMP}"

log_info "${COMP}: ${REPO}"
log_info "  commit: ${COMMIT}"
log_info "  dir:    ${DEST}"

if [ -d "${DEST}/.git" ]; then
    cd "${DEST}"
    git remote set-url origin "${REPO}"
else
    rm -rf "${DEST}"
    log_info "Cloning..."
    mkdir -p "${DEST}"
    cd "${DEST}"
    git init --quiet
    git remote add origin "${REPO}"
fi

if ! git cat-file -e "${COMMIT}^{commit}" 2>/dev/null; then
    log_info "Fetching commit..."
    # GitHub serves any commit by hash directly. A server without this
    # capability fails here - then take the branch tip (the pin must be it).
    if ! out="$(git fetch --depth 1 origin "${COMMIT}" 2>&1)"; then
        log_warning "Server does not serve the commit by hash, fetching branch ${BRANCH}"
        git fetch --depth 1 origin "${BRANCH}"
    else
        echo "${out}" | tail -3
    fi
fi
git checkout --quiet --detach "${COMMIT}"

if [ "${COMP}" = "edk2" ] && [ -n "${EDK2_SUBMODULES}" ]; then
    log_info "Submodules:"
    for sm in ${EDK2_SUBMODULES}; do
        log_info "  ${sm}"
    done
    # Without --depth: the pinned submodule commits are old and are not
    # present in a shallow clone of the default branch.
    git submodule update --init --quiet ${EDK2_SUBMODULES}
fi

log_info "Done: ${COMP} @ $(git rev-parse --short HEAD) ($(git log -1 --format=%cd --date=short))"
