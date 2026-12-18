#!/bin/bash
# scripts/fetch.sh - fetch a component at exactly the pinned commit.
#
#   fetch.sh atf | edk2
#
# Settings come from configs/<name>-source.conf (REPO, BRANCH, COMMIT, optional
# <NAME>_SUBMODULES). The history is shallow: only the needed commit is
# requested, so gigabytes of history are not downloaded. Re-running downloads
# nothing when the commit is already there; when the pin in the config changes,
# the tree is switched to the new commit.
#
# A fresh tree is cloned in one go together with the configured submodules when
# the pin is the branch tip (git clone --recurse-submodules). When the pin is
# an older commit, cloning the tip first would only waste traffic: exactly the
# pinned commit is fetched and its submodules are initialised at the commits
# recorded in the tree.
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

# Only a component whose config names submodules gets them (edk2). The TF-A
# tree carries submodules on review.trustedfirmware.org that the build never
# uses - they must not be touched.
SUBMODULES=""
ALL_SUBMODULES=0
if [ "${COMP}" = "edk2" ]; then
    SUBMODULES="${EDK2_SUBMODULES:-}"
    # "all" or empty: every submodule of the tree; otherwise only the listed paths
    if [ -z "${SUBMODULES}" ] || [ "${SUBMODULES}" = "all" ]; then
        SUBMODULES=""
        ALL_SUBMODULES=1
    fi
fi
SUBMODULE_OPTS=""
if [ "${ALL_SUBMODULES}" -eq 0 ]; then
    for sm in ${SUBMODULES}; do
        SUBMODULE_OPTS="${SUBMODULE_OPTS} --recurse-submodules=${sm}"
    done
else
    SUBMODULE_OPTS="--recurse-submodules"
fi

log_info "${COMP}: ${REPO}"
log_info "  commit: ${COMMIT}"
log_info "  dir:    ${DEST}"

if [ -d "${DEST}/.git" ]; then
    cd "${DEST}"
    git remote set-url origin "${REPO}"
    # The tree carries the project patches (see apply-patches.sh). When the pin
    # changes they would block the checkout; drop them, the build re-applies them
    # on the new commit (make <comp>-build depends on <comp>-patches-apply).
    if [ "$(git rev-parse HEAD)" != "${COMMIT}" ]; then
        log_info "Switching pin: dropping applied patches"
        git checkout --quiet -- .
        git clean -fdq
    fi
else
    rm -rf "${DEST}"
    mkdir -p "${DEST}"
    if [ -n "$(git ls-remote --heads origin "${BRANCH}" 2>/dev/null | cut -f1 | grep -x "${COMMIT}")" ]; then
        # The pin is the branch tip: one clone, submodules included.
        log_info "Cloning branch ${BRANCH} with submodules..."
        git clone --quiet --depth 1 --branch "${BRANCH}" ${SUBMODULE_OPTS} "${REPO}" "${DEST}"
        cd "${DEST}"
        git checkout --quiet --detach "${COMMIT}"
    else
        # An older commit: fetch only it, then its submodules at the recorded commits.
        log_info "Cloning..."
        cd "${DEST}"
        git init --quiet
        git remote add origin "${REPO}"
        if ! git cat-file -e "${COMMIT}^{commit}" 2>/dev/null; then
            log_info "Fetching commit..."
            # GitHub serves any commit by hash directly. A server without this
            # capability answers with an error - then take the branch tip (the
            # pin must be it).
            if ! out="$(git fetch --depth 1 origin "${COMMIT}" 2>&1)"; then
                log_warning "Server does not serve the commit by hash, fetching branch ${BRANCH}"
                git fetch --depth 1 origin "${BRANCH}"
            else
                echo "${out}" | tail -3
            fi
        fi
        git checkout --quiet --detach "${COMMIT}"
        if [ "${ALL_SUBMODULES}" -eq 1 ] || [ -n "${SUBMODULES}" ]; then
            log_info "Submodules (all):"
            # Without --depth: the pinned submodule commits are old and are not
            # present in a shallow clone of the default branch.
            git submodule update --init --quiet --jobs 4 ${SUBMODULES}
        fi
    fi
fi

if ! git cat-file -e "${COMMIT}^{commit}" 2>/dev/null; then
    log_info "Fetching commit..."
    if ! out="$(git fetch --depth 1 origin "${COMMIT}" 2>&1)"; then
        log_warning "Server does not serve the commit by hash, fetching branch ${BRANCH}"
        git fetch --depth 1 origin "${BRANCH}"
    else
        echo "${out}" | tail -3
    fi
fi
git checkout --quiet --detach "${COMMIT}"
if [ "${ALL_SUBMODULES}" -eq 1 ] || [ -n "${SUBMODULES}" ]; then
    # Brings the submodules to the commits recorded in the checked-out tree
    # (no-op when they are already there). --init also covers a submodule that
    # was added to the list after the tree had been cloned.
    git submodule update --init --quiet --jobs 4 ${SUBMODULES}
fi

log_info "Done: ${COMP} @ $(git rev-parse --short HEAD) ($(git log -1 --format=%cd --date=short))"
