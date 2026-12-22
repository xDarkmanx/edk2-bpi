#!/bin/bash
# scripts/infra.sh - the apt repository stack and the HTTP Boot files (infra/).
#
# Runs on the host (make infra-*). The stack itself is Docker Compose in
# infra/: aptly (the repository), aptly-gw (the API of the panel) and caddy
# (the site). Its state lives in infra/data/, which is not tracked by git:
#   data/aptly/      repository database, pool of packages, GPG keys, publication
#   data/backend/    users, tokens and audit of the panel
#   data/boot/       the files of HTTP Boot, served at /boot/:
#     grub/          bootaa64.efi - GRUB with its configuration built in
#     installer/     kernel and initrd of the installer
#     preseed/       preseed.cfg
#
# Usage: scripts/infra.sh <command>
#   env      infra/.env from .env.example with a generated ADMIN_PASS (once)
#   dirs     the data directories
#   build    env, dirs, docker compose build
#   up       build, then docker compose up -d
#   down     stop and remove the containers (data and volumes stay)
#   logs     follow the logs of the containers
#   ps       status of the containers
#   clean    down, remove the images and the volumes of caddy (data/ stays)
set -e
set -o pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=common.sh
source "${SCRIPT_DIR}/common.sh"

INFRA_DIR="${PROJECT_DIR}/infra"
DATA_DIR="${INFRA_DIR}/data"
BOOT_DIR="${DATA_DIR}/boot"
BOOT_SUBDIRS="grub installer preseed"

# Compose runs in infra/: the .env file and the relative paths of the volumes
# are looked up there.
compose() {
	( cd "${INFRA_DIR}" && docker compose "$@" )
}

# The address of the extra plain-HTTP site of the Caddyfile, the one of HTTP
# Boot. The UEFI client has no TLS and follows no redirects, so its files
# never move to HTTPS: with a domain in SITE_ADDRESS the panel is HTTPS and
# port 80 stays plain for /boot/; with ":80" (LAN) the main site is port 80
# itself and the extra site takes a port nobody publishes.
boot_site_address() {
	local site
	site="$(sed -n 's/^SITE_ADDRESS=//p' "${INFRA_DIR}/.env" | tail -1)"
	case "${site}" in
		:* | "") echo "http://:8090" ;;
		*) echo "http://:80" ;;
	esac
}

check_docker() {
	docker info >/dev/null 2>&1 || log_error "Docker is not running or not available to the current user"
	docker compose version >/dev/null 2>&1 || log_error "Docker Compose v2 is not available (docker compose)"
}

cmd_env() {
	local pass
	if [ -f "${INFRA_DIR}/.env" ]; then
		log_info "${INFRA_DIR}/.env already exists"
		return
	fi
	pass="$(openssl rand -hex 12)"
	sed "s|^ADMIN_PASS=.*|ADMIN_PASS=${pass}|" "${INFRA_DIR}/.env.example" >"${INFRA_DIR}/.env"
	chmod 600 "${INFRA_DIR}/.env"
	log_success "${INFRA_DIR}/.env created, ADMIN_PASS generated (first login of the panel, see the file)"
}

cmd_dirs() {
	local dir
	mkdir -p "${DATA_DIR}/aptly" "${DATA_DIR}/backend"
	for dir in ${BOOT_SUBDIRS}; do
		mkdir -p "${BOOT_DIR}/${dir}"
	done
	chmod 700 "${DATA_DIR}"
	if [ ! -f "${BOOT_DIR}/README.txt" ]; then
		cat >"${BOOT_DIR}/README.txt" <<'EOF'
The files of HTTP Boot, served by caddy at http://<host>/boot/

  grub/bootaa64.efi     GRUB with its configuration built in. The firmware
                        starts here: http://<host>/boot/grub/bootaa64.efi
  installer/            kernel and initrd of the installer, loaded by GRUB
  preseed/preseed.cfg   the answers of debian-installer
EOF
	fi
	log_success "data directories: ${DATA_DIR}/{aptly,backend,boot/{grub,installer,preseed}}"
}

cmd_build() {
	check_docker
	cmd_env
	cmd_dirs
	log_info "Building the containers of infra/ (aptly, aptly-gw, caddy)"
	if [ "${INFRA_PULL:-0}" = "1" ]; then
		compose build --pull
	else
		compose build
	fi
	log_success "containers built. Next: make infra-up"
}

cmd_up() {
	local port
	cmd_build
	for port in 80 443; do
		if ss -ltnH "sport = :${port}" 2>/dev/null | grep -q .; then
			log_warning "port ${port} is busy on the host: the stack does not start until it is free"
		fi
	done
	log_info "Starting the stack (BOOT_SITE_ADDRESS=$(boot_site_address))"
	BOOT_SITE_ADDRESS="$(boot_site_address)" compose up -d --remove-orphans
	compose ps
	log_success "panel: http://<host>/   HTTP Boot: http://<host>/boot/grub/bootaa64.efi   logs: make infra-logs"
}

cmd_down() {
	check_docker
	compose down --remove-orphans
	log_success "containers removed, ${DATA_DIR}/ and the caddy volumes kept"
}

cmd_logs() {
	compose logs -f --tail 200
}

cmd_ps() {
	compose ps
}

cmd_clean() {
	check_docker
	compose down -v --rmi all --remove-orphans
	log_success "containers, images and caddy volumes removed, ${DATA_DIR}/ kept"
}

usage() {
	sed -n '/^# Usage:/,/^set -e/p' "$0" | sed '$d' | cut -c3-
}

case "${1:-}" in
	env) cmd_env ;;
	dirs) cmd_dirs ;;
	build) cmd_build ;;
	up) cmd_up ;;
	down) cmd_down ;;
	logs) cmd_logs ;;
	ps) cmd_ps ;;
	clean) cmd_clean ;;
	*)
		usage
		[ -n "${1:-}" ] && log_error "unknown command: $1"
		exit 1
		;;
esac
