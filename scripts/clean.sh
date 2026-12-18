#!/bin/bash
# scripts/clean.sh - reset a component tree to the pinned commit: drops the
# patches, the build results (including the EDK2 BaseTools) and leftovers.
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
    *)    log_error "usage: $0 atf|edk2" ;;
esac

# Build directories under output/ are not touched: they hold the artifacts
# of the other steps
