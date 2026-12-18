#!/bin/bash
# scripts/common.sh - shared paths and helpers for the project scripts.
#
# The scripts run in two places: on the host (fetching sources, working with
# patches) and inside the build container (compiling). The project root is
# derived from the location of this file, so no environment variables are
# required.
#
# PROJECT_DIR is the project root. It is deliberately not called WORKSPACE:
# EDK2 uses that name for its own tree, and build-edk2.sh exports it with a
# different value.
set -e

export PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export OUTPUT_DIR="${PROJECT_DIR}/output"
export SCRIPTS_DIR="${PROJECT_DIR}/scripts"
export SOURCES_DIR="${PROJECT_DIR}/sources"
export PATCHES_DIR="${PROJECT_DIR}/patches"
export ATF_SRC_DIR="${SOURCES_DIR}/atf"
# Not "edk2": EDK2 decides whether a path lies inside WORKSPACE by a plain
# string prefix (build.py: normpath(p).find(WORKSPACE) == 0), so a sibling
# directory "edk2-platforms" would be taken for "inside edk2" and its path
# would be cut short. No WORKSPACE/PACKAGES_PATH entry may be a prefix of another.
export EDK2_SRC_DIR="${SOURCES_DIR}/edk2-core"
# The EDK2 platform is part of the project (tracked in git under sources/),
# it is never cloned
export EDK2_PLATFORM_DIR="${SOURCES_DIR}/edk2-platforms"

mkdir -p "${OUTPUT_DIR}"/{atf,edk2,images,logs} "${SOURCES_DIR}"

# Output colours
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
        log_error "Required tool not found: $1"
    fi
}

check_cross_gcc() {
    if ! command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
        log_error "aarch64-linux-gnu-gcc not found. Build inside the container: make docker-build"
    fi
    log_info "Cross compiler: $(aarch64-linux-gnu-gcc --version | head -1)"
}

# Read the source settings of a component from configs/<name>-source.conf
# into REPO, BRANCH, COMMIT and DEST. The commit is what gets checked out;
# the branch only tells where the commit came from.
#   load_source_config atf|edk2
load_source_config() {
    local comp="$1"
    local conf="${PROJECT_DIR}/configs/${comp}-source.conf"
    [ -f "${conf}" ] || log_error "Source config not found: ${conf}"
    local upper
    upper="$(echo "${comp}" | tr '[:lower:]' '[:upper:]')"
    # A pin given in the environment overrides the config, for a build with
    # another commit without editing the file:
    #   make uefi-image ATF_COMMIT=<sha> ATF_BRANCH=<branch>
    # The values are taken before the config is sourced.
    local v_repo="${upper}_REPO" v_branch="${upper}_BRANCH" v_commit="${upper}_COMMIT"
    local o_repo="${!v_repo:-}" o_branch="${!v_branch:-}" o_commit="${!v_commit:-}"
    # shellcheck source=/dev/null
    source "${conf}"
    REPO="${!v_repo}"
    BRANCH="${!v_branch}"
    COMMIT="${!v_commit}"
    [ -n "${o_repo}" ] && REPO="${o_repo}"
    [ -n "${o_branch}" ] && BRANCH="${o_branch}"
    [ -n "${o_commit}" ] && { COMMIT="${o_commit}"; log_info "  pin overridden from the command line: ${COMMIT}"; }
    # Optional <COMP>_DIR in the config names the directory instead of <comp>
    local v_dir="${upper}_DIR"
    DEST="${SOURCES_DIR}/${!v_dir:-$comp}"
    [ -n "${REPO}" ] && [ -n "${COMMIT}" ] || log_error "${conf} must define ${upper}_REPO and ${upper}_COMMIT"
}

# Apply patches/<comp>/series to the component tree (patch -p1 from the tree
# root). Idempotent: a patch that is already applied (the reverse dry run
# succeeds) is skipped, so running it again is safe.
#   apply_patch_series atf|edk2 <tree>
apply_patch_series() {
    local comp="$1"
    local tree="$2"
    local pdir="${PATCHES_DIR}/${comp}"
    local series="${pdir}/series"

    [ -d "${tree}/.git" ] || log_error "${comp} sources are not fetched. Run: make ${comp}-fetch"
    if [ ! -f "${series}" ]; then
        log_warning "${series} not found, no ${comp} patches to apply"
        return 0
    fi

    local total=0 applied=0 line name file log
    cd "${tree}"
    while IFS= read -r line || [ -n "${line}" ]; do
        line="$(echo "${line}" | sed 's/#.*//' | xargs)"
        [ -z "${line}" ] && continue
        file="${pdir}/${line}"
        [ -f "${file}" ] || log_error "Patch listed in series not found: ${line}"
        total=$((total + 1))
        name="$(basename "${file}")"
        log_info "Patch: ${name}"
        # Check "already applied?" first: a plain --forward attempt on an
        # applied patch spews "Reversed patch detected" and leaves .rej files.
        if patch --strip=1 --reverse --dry-run --quiet --input="${file}" >/dev/null 2>&1; then
            log_info "  already applied"
            applied=$((applied + 1))
        elif log="$(patch --strip=1 --forward --quiet --input="${file}" 2>&1)"; then
            log_success "  applied"
            applied=$((applied + 1))
        else
            echo "${log}"
            log_error "  failed to apply ${name}"
        fi
    done < "${series}"
    log_info "${comp} patches: ${applied} of ${total} applied"
}

# Reset a component tree to the pinned commit: drops the patches, the build
# results and leftovers (.rej/.orig).
#   reset_source_tree <tree>
reset_source_tree() {
    local tree="$1"
    if [ ! -d "${tree}/.git" ]; then
        log_warning "Tree ${tree} is not fetched, nothing to clean"
        return 0
    fi
    cd "${tree}"
    git reset --hard --quiet HEAD
    git clean --force -d -x --quiet
    log_success "Tree reset to $(git rev-parse --short HEAD) (patches and build results removed)"
}
