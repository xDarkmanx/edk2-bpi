# Makefile - UEFI firmware (TF-A + EDK2) for the Banana Pi BPI-R4 (MT7988A).
#
# Full description in README.md; list of targets: make help
#
# Compilation runs inside a Docker container with an aarch64 cross compiler
# (target docker-build), so the result does not depend on the host. Fetching
# the sources and working with patches happens on the host: only git and
# patch are needed there.

.PHONY: help \
	docker-build docker-shell docker-clean check-docker check-structure preflight dts-sync \
	fetch-all \
	atf-fetch atf-info atf-clean atf-patches-list atf-patches-apply atf-patches-apply-safe \
	atf-build \
	edk2-fetch edk2-info edk2-clean edk2-patches-list edk2-patches-apply edk2-patches-apply-safe \
	edk2-build \
	create-sd-image uefi-image image-info clean-images check-sdmmc-boot \
	infra-env infra-dirs infra-build infra-up infra-down infra-logs infra-ps infra-clean

GREEN  := \033[0;32m
YELLOW := \033[1;33m
BLUE   := \033[0;34m
RED    := \033[0;31m
NC     := \033[0m

# Docker image with the build tools
IMAGE_NAME := bpi-r4-uefi-builder
IMAGE_TAG  := latest

# Build parameters (see scripts/*.sh). Comments go on their own lines: make
# keeps the spaces before "#" as part of the value.
# RAM         - DDR4 size of the board: 4g | 8g
# BOOT        - boot device of BL2: sdmmc (verified) | snand | spim-nand | emmc | nor
# COMPRESS    - 1 = xz-compress BL31/BL33 inside the FIP
# EDK2_BUILD  - DEBUG (log on UART) | RELEASE
# IMAGE_MB    - SD image size, MiB (25; the image carries the firmware only,
#               the OS partitions are created on the card afterwards)
RAM        ?= 8g
BOOT       ?= sdmmc
COMPRESS   ?= 0
EDK2_BUILD ?= DEBUG
IMAGE_MB   ?= 25

# Infrastructure (infra/): the apt repository stack and the files of HTTP Boot.
# INFRA_PULL - 1 = pull the newer base images before the build
INFRA_PULL ?= 0

# On the host (fetch, patches, info)
HOST_RUN = bash $(PWD)/scripts

# In the container: the project is mounted at /workspace. The container user
# is builder (uid 1000); when the host uid differs, the container runs as the
# host user, otherwise it could not write to the mounted tree.
UID_GID := $(shell id -u):$(shell id -g)
USER_OPTS := $(if $(filter 1000,$(shell id -u)),,--user $(UID_GID) -e HOME=/tmp)
# Docker options (volume, user) come first, then -e variables, then the image,
# then the command: everything after the image name is the command.
IMAGE = $(IMAGE_NAME):$(IMAGE_TAG)
DOCKER_RUN = docker run --rm -v $(PWD):/workspace $(USER_OPTS)
MAKE_N = $(MAKE) --no-print-directory -n

help:
	@printf '%b\n' "$(GREEN)=== BPI-R4 UEFI: TF-A (BL2 + BL31) + EDK2 (BL33) ===$(NC)"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Preparation ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make docker-build$(NC)            - Docker image with the aarch64 cross compiler (once)"
	@printf '%b\n' "  $(YELLOW)make fetch-all$(NC)               - TF-A and EDK2 sources at the pinned commits (host, needs git)"
	@printf '%b\n' "  $(YELLOW)make check-structure$(NC)         - check the project structure"
	@printf '%b\n' "  $(YELLOW)make preflight$(NC)               - static check of the EDK2 platform, no build"
	@printf '%b\n' "  $(YELLOW)make dts-sync$(NC)                - device tree sources of the vanilla kernel (configs/dts-source.conf) into the platform, needs sources/linux"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Build (in the container) ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make uefi-image$(NC)              - everything: EDK2 -> BL2 + FIP -> SD image (output/images/)"
	@printf '%b\n' "  $(YELLOW)make edk2-build$(NC)              - EDK2 -> output/edk2/BL33_AP_UEFI.Fv (EDK2_BUILD=RELEASE for no debug)"
	@printf '%b\n' "  $(YELLOW)make atf-build$(NC)               - BL2 + FIP + the BL2 for the SPI NAND -> output/atf/ (BOOT= RAM= COMPRESS=1)"
	@printf '%b\n' "  $(YELLOW)make create-sd-image$(NC)         - SD image from ready bl2/fip (RAM= IMAGE_MB= COMPRESS=1)"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Patches (patches/<component>/series) ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make atf-patches-list$(NC) / $(YELLOW)make edk2-patches-list$(NC)"
	@printf '%b\n' "  $(YELLOW)make atf-patches-apply-safe$(NC)  - reset the TF-A tree -> apply patches"
	@printf '%b\n' "  $(YELLOW)make edk2-patches-apply-safe$(NC) - reset the EDK2 tree (incl. Build/) -> apply patches"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Info and cleanup ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make atf-info$(NC) / $(YELLOW)make edk2-info$(NC)      - which commit is checked out, are patches applied"
	@printf '%b\n' "  $(YELLOW)make atf-clean$(NC) / $(YELLOW)make edk2-clean$(NC)    - reset the tree to the commit (drops patches and build)"
	@printf '%b\n' "  $(YELLOW)make image-info$(NC) / $(YELLOW)make clean-images$(NC) - list / remove SD images"
	@printf '%b\n' "  $(YELLOW)make docker-shell$(NC)            - shell in the build container"
	@printf '%b\n' "  $(YELLOW)make docker-clean$(NC)            - remove the Docker image"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Infrastructure (infra/): apt repository + HTTP Boot ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make infra-build$(NC)            - data directories, .env, containers of the stack (aptly, aptly-gw, caddy)"
	@printf '%b\n' "  $(YELLOW)make infra-up$(NC)               - build and start; HTTP Boot files: infra/data/boot/, served at /boot/"
	@printf '%b\n' "  $(YELLOW)make infra-down$(NC) / $(YELLOW)make infra-logs$(NC) / $(YELLOW)make infra-ps$(NC) / $(YELLOW)make infra-clean$(NC)"
	@echo ""
	@printf '%b\n' "$(BLUE)Parameters: RAM=$(RAM) BOOT=$(BOOT) COMPRESS=$(COMPRESS) EDK2_BUILD=$(EDK2_BUILD) IMAGE_MB=$(IMAGE_MB) INFRA_PULL=$(INFRA_PULL)$(NC)"

# === Preparation ===

# Sources of exactly the versions the project is verified with (configs/*-source.conf)
fetch-all: atf-fetch edk2-fetch
	@echo ""
	@$(MAKE) --no-print-directory atf-info edk2-info
	@echo ""
	@printf '%b\n' "$(GREEN)Sources are ready.$(NC) Next:"
	@echo "  make atf-patches-apply-safe edk2-patches-apply-safe   # once after fetch"
	@echo "  make uefi-image                                        # build (needs make docker-build)"

# ATF_COMMIT/ATF_BRANCH/EDK2_COMMIT/EDK2_COMMIT on the make command line select another
# pin for one build without editing configs/ (A/B tests on the board)
atf-fetch:
	@ATF_COMMIT="$(ATF_COMMIT)" ATF_BRANCH="$(ATF_BRANCH)" $(HOST_RUN)/fetch.sh atf

edk2-fetch:
	@EDK2_COMMIT="$(EDK2_COMMIT)" EDK2_BRANCH="$(EDK2_BRANCH)" $(HOST_RUN)/fetch.sh edk2

atf-info:
	@$(HOST_RUN)/source-info.sh atf

edk2-info:
	@$(HOST_RUN)/source-info.sh edk2

atf-clean:
	@$(HOST_RUN)/clean.sh atf

edk2-clean:
	@$(HOST_RUN)/clean.sh edk2

atf-patches-list edk2-patches-list:
	@dir=patches/$(subst -patches-list,,$@); \
	echo "$$dir/series (apply order):"; \
	grep -v -E '^[[:space:]]*(#|$$)' $$dir/series | sed 's/^/  /'; \
	for p in $$dir/*.patch; do \
		grep -q -x -F "$$(basename $$p)" <(grep -v -E '^[[:space:]]*(#|$$)' $$dir/series) || \
			printf '%b\n' "$(YELLOW)  not in series (not applied): $$(basename $$p)$(NC)"; \
	done

atf-patches-apply:
	@$(HOST_RUN)/apply-patches.sh atf

edk2-patches-apply:
	@$(HOST_RUN)/apply-patches.sh edk2

# "Safe" = reset the tree first, so the patches land on the clean commit
atf-patches-apply-safe: atf-clean atf-patches-apply

edk2-patches-apply-safe: edk2-clean edk2-patches-apply

check-docker:
	@printf '%b\n' "$(BLUE)Checking Docker...$(NC)"
	@if docker info >/dev/null 2>&1; then \
		printf '%b\n' "$(GREEN)ok$(NC) Docker is running"; \
	else \
		printf '%b\n' "$(RED)FAIL$(NC) Docker is not running or not available to the current user"; \
		exit 1; \
	fi
	@# Everything after the image name is the command: a dry run must never show
	@# a docker option behind the image (18.12.2026: "-e" was taken for a program).
	@# The pattern is a regex on purpose: its own text in the dry run must not match it;
	@# MAKE_N hides the make invocation from the dry run, which would run it.
	@if $(MAKE_N) uefi-image 2>/dev/null | tr '\n' ' ' | grep -qE '$(IMAGE_NAME):[a-z0-9]+ -'; then \
		printf '%b\n' "$(RED)FAIL$(NC) a docker option follows the image name in the Makefile" >&2; \
		exit 1; \
	fi

check-structure:
	@printf '%b\n' "$(BLUE)Checking the project structure...$(NC)"
	@ok=1; \
	for dir in configs patches/atf patches/edk2 scripts tools docs \
			sources/edk2-platforms/Platform/BananaPi/BPI-R4 sources/edk2-platforms/Silicon/MediaTek/MT7988; do \
		if [ -d "$$dir" ]; then printf '%b\n' "$(GREEN)ok$(NC)   $$dir"; \
		else printf '%b\n' "$(RED)FAIL$(NC) $$dir - missing"; ok=0; fi; \
	done; \
	for file in Makefile Dockerfile LICENSE README.md scripts/common.sh scripts/fetch.sh \
			configs/atf-source.conf configs/edk2-source.conf configs/dts-source.conf \
			patches/atf/series patches/edk2/series \
			sources/edk2-platforms/Platform/BananaPi/BPI-R4/BPI_R4.dsc \
			sources/edk2-platforms/Silicon/MediaTek/MT7988/MT7988.fdf; do \
		if [ -f "$$file" ]; then printf '%b\n' "$(GREEN)ok$(NC)   $$file"; \
		else printf '%b\n' "$(RED)FAIL$(NC) $$file - missing"; ok=0; fi; \
	done; \
	echo ""; \
	for src in sources/atf sources/edk2-core; do \
		if [ -d "$$src/.git" ]; then printf '%b\n' "$(GREEN)ok$(NC)   $$src fetched"; \
		else printf '%b\n' "$(YELLOW)WARN$(NC) $$src not fetched - make fetch-all"; fi; \
	done; \
	[ $$ok -eq 1 ]

# Static check of the platform without a build (needs sources/edk2-core)
preflight:
	@python3 tools/preflight.py

# Device tree sources of the board: the dtsi files and dt-bindings headers of the
# vanilla kernel at DTS_COMMIT (configs/dts-source.conf), read from the kernel clone
# sources/linux with git show, whatever branch it has checked out. The board DTS
# and the overlays of the firmware live next to them and are not touched.
dts-sync:
	@python3 tools/sync-dts.py

docker-build: check-docker
	@printf '%b\n' "$(BLUE)Building the Docker image $(IMAGE_NAME):$(IMAGE_TAG)...$(NC)"
	@docker build -t $(IMAGE) .
	@printf '%b\n' "$(GREEN)ok$(NC) Image built"

docker-shell: check-docker
	@printf '%b\n' "$(BLUE)Shell in the build container (the project is mounted at /workspace)...$(NC)"
	@docker run --rm -it $(USER_OPTS) \
		-v $(PWD):/workspace \
		-e "WORKSPACE=/workspace" \
		$(IMAGE)

docker-clean:
	@printf '%b\n' "$(BLUE)Removing the Docker image $(IMAGE_NAME):$(IMAGE_TAG)...$(NC)"
	@docker rmi $(IMAGE) 2>/dev/null || true
	@printf '%b\n' "$(GREEN)ok$(NC) Done"

# === Infrastructure (infra/): the apt repository and the HTTP Boot files ===
# Everything runs on the host through scripts/infra.sh; the state is in
# infra/data/ (not tracked), the files of HTTP Boot in infra/data/boot/.

infra-env:
	@bash scripts/infra.sh env

infra-dirs:
	@bash scripts/infra.sh dirs

infra-build: check-docker
	@INFRA_PULL=$(INFRA_PULL) bash scripts/infra.sh build

infra-up: check-docker
	@INFRA_PULL=$(INFRA_PULL) bash scripts/infra.sh up

infra-down:
	@bash scripts/infra.sh down

infra-logs:
	@bash scripts/infra.sh logs

infra-ps:
	@bash scripts/infra.sh ps

infra-clean:
	@bash scripts/infra.sh clean

# === TF-A: BL2 + BL31 + FIP ===

atf-build: check-docker atf-fetch atf-patches-apply
	@printf '%b\n' "$(BLUE)Building TF-A: BOOT=$(BOOT) RAM=$(RAM) COMPRESS=$(COMPRESS)$(NC)"
	@$(DOCKER_RUN) -e BOOT=$(BOOT) -e RAM=$(RAM) -e COMPRESS=$(COMPRESS) \
		$(IMAGE) bash /workspace/scripts/build-atf.sh

# === EDK2: BL33 ===

edk2-build: check-docker edk2-fetch edk2-patches-apply
	@printf '%b\n' "$(BLUE)Building EDK2: EDK2_BUILD=$(EDK2_BUILD)$(NC)"
	@$(DOCKER_RUN) -e EDK2_BUILD=$(EDK2_BUILD) \
		$(IMAGE) bash /workspace/scripts/build-edk2.sh

# === SD image ===

create-sd-image: check-docker
	@printf '%b\n' "$(BLUE)SD image: RAM=$(RAM) IMAGE_MB=$(IMAGE_MB) COMPRESS=$(COMPRESS)$(NC)"
	@$(DOCKER_RUN) -e RAM=$(RAM) -e BOOT=$(BOOT) -e IMAGE_MB=$(IMAGE_MB) -e COMPRESS=$(COMPRESS) \
		$(IMAGE) bash /workspace/scripts/create-sd-image.sh

# Everything at once: EDK2 (BL33) -> TF-A with this BL33 -> SD image.
#
# edk2-build is the first prerequisite on purpose: atf-build by itself does
# not depend on EDK2, otherwise uefi-image would build TF-A from a stale
# BL33_AP_UEFI.Fv. Do not run with -j: the prerequisite order is only
# guaranteed for a sequential make.
check-sdmmc-boot:
	@[ "$(BOOT)" = "sdmmc" ] || { \
		echo "uefi-image builds an SD card image: BOOT must be sdmmc (got $(BOOT))" >&2; \
		echo "For another boot device: make atf-build BOOT=... - BL2/FIP in output/atf/" >&2; exit 1; }

uefi-image: check-sdmmc-boot edk2-build atf-build create-sd-image
	@printf '%b\n' "$(GREEN)ok$(NC) Done:"
	@ls -lh output/images/*.img 2>/dev/null | tail -1

clean-images:
	@printf '%b\n' "$(BLUE)Removing SD images...$(NC)"
	@rm -f output/images/*.img output/images/*.img.xz output/images/*.img.sha256
	@printf '%b\n' "$(GREEN)ok$(NC) Images removed"

image-info:
	@printf '%b\n' "$(BLUE)=== SD images (output/images) ===$(NC)"
	@ls -lh output/images/* 2>/dev/null || echo "  none - make uefi-image"
	@echo ""
	@printf '%b\n' "$(BLUE)=== BL2 / FIP (output/atf) ===$(NC)"
	@ls -lh output/atf/* 2>/dev/null || echo "  none - make atf-build"
	@echo ""
	@printf '%b\n' "$(BLUE)=== BL33 (output/edk2) ===$(NC)"
	@ls -lh output/edk2/*.Fv 2>/dev/null || echo "  none - make edk2-build"
