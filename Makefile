# Makefile — сборка UEFI-прошивки (TF-A + EDK2) для Banana Pi BPI-R4 (MT7988A).
#
# Полное описание — в README.md; список целей: make help
#
# Компиляция идёт в Docker-контейнере с кросс-компилятором aarch64 (цель
# docker-build), чтобы не зависеть от хоста. Загрузка исходников и работа с
# патчами идут на хосте: нужен только git и patch.

.PHONY: help \
	docker-build docker-shell docker-clean check-docker check-structure preflight \
	fetch-all \
	atf-fetch atf-info atf-clean atf-patches-list atf-patches-apply atf-patches-apply-safe \
	atf-build \
	edk2-fetch edk2-info edk2-clean edk2-patches-list edk2-patches-apply edk2-patches-apply-safe \
	edk2-build \
	create-sd-image uefi-image image-info clean-images

GREEN  := \033[0;32m
YELLOW := \033[1;33m
BLUE   := \033[0;34m
RED    := \033[0;31m
NC     := \033[0m

# Образ Docker с инструментами сборки
IMAGE_NAME := bpi-r4-uefi-builder
IMAGE_TAG  := latest

# Параметры сборки (см. scripts/*.sh). Комментарии — только на отдельных
# строках: make сохраняет пробелы перед «#» как часть значения.
# RAM        — объём DDR4 на плате: 4g | 8g
# BOOT      — устройство загрузки BL2: sdmmc (проверен) | spim-nand | emmc | nor
# COMPRESS  — 1 = сжать BL31/BL33 внутри FIP (xz)
# EDK2_BUILD — DEBUG (лог в UART) | RELEASE
# ESP_MB    — размер раздела ESP в образе SD, МиБ
# IMAGE_MB  — размер образа SD, МиБ (auto = ESP_MB + 24)
RAM        ?= 8g
BOOT       ?= sdmmc
COMPRESS   ?= 0
EDK2_BUILD ?= DEBUG
ESP_MB     ?= 512
IMAGE_MB   ?= auto

# На хосте (загрузка, патчи, информация)
HOST_RUN = bash $(PWD)/scripts

# В контейнере: проект монтируется в /workspace. Пользователь в контейнере —
# builder (uid 1000); если на хосте uid другой, контейнер запускается от
# пользователя хоста, иначе он не сможет писать в смонтированное дерево.
UID_GID := $(shell id -u):$(shell id -g)
USER_OPTS := $(if $(filter 1000,$(shell id -u)),,--user $(UID_GID) -e HOME=/tmp)
DOCKER_RUN = docker run --rm -v $(PWD):/workspace $(USER_OPTS) $(IMAGE_NAME):$(IMAGE_TAG)

help:
	@printf '%b\n' "$(GREEN)=== BPI-R4 UEFI: TF-A (BL2 + BL31) + EDK2 (BL33) ===$(NC)"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Подготовка ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make docker-build$(NC)             - образ Docker с кросс-компилятором (один раз)"
	@printf '%b\n' "  $(YELLOW)make fetch-all$(NC)                - исходники TF-A и EDK2 на запиненных коммитах (хост, нужен git)"
	@printf '%b\n' "  $(YELLOW)make check-structure$(NC)          - проверка структуры проекта"
	@printf '%b\n' "  $(YELLOW)make preflight$(NC)                - статическая проверка платформы EDK2 без сборки"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Сборка (в контейнере) ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make uefi-image$(NC)               - всё: EDK2 → BL2 + FIP → образ SD (output/images/)"
	@printf '%b\n' "  $(YELLOW)make edk2-build$(NC)               - EDK2 → output/edk2/BL33_AP_UEFI.Fv (EDK2_BUILD=RELEASE — без отладки)"
	@printf '%b\n' "  $(YELLOW)make atf-build$(NC)                - BL2 + FIP → output/atf/ (BOOT= RAM= COMPRESS=1)"
	@printf '%b\n' "  $(YELLOW)make create-sd-image$(NC)          - образ SD из готовых bl2/fip (RAM= ESP_MB= IMAGE_MB= COMPRESS=1)"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Патчи (patches/<компонент>/series) ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make atf-patches-list$(NC) / $(YELLOW)make edk2-patches-list$(NC)"
	@printf '%b\n' "  $(YELLOW)make atf-patches-apply-safe$(NC)   - сброс дерева ATF → применить патчи"
	@printf '%b\n' "  $(YELLOW)make edk2-patches-apply-safe$(NC)  - сброс дерева EDK2 (включая Build/) → применить патчи"
	@echo ""
	@printf '%b\n' "$(BLUE)--- Информация и очистка ---$(NC)"
	@printf '%b\n' "  $(YELLOW)make atf-info$(NC) / $(YELLOW)make edk2-info$(NC)       - какой коммит загружен, применены ли патчи"
	@printf '%b\n' "  $(YELLOW)make atf-clean$(NC) / $(YELLOW)make edk2-clean$(NC)     - сброс дерева к коммиту (снимает патчи и сборку)"
	@printf '%b\n' "  $(YELLOW)make image-info$(NC) / $(YELLOW)make clean-images$(NC)  - список / удаление образов SD"
	@printf '%b\n' "  $(YELLOW)make docker-shell$(NC)             - оболочка в контейнере сборки"
	@printf '%b\n' "  $(YELLOW)make docker-clean$(NC)             - удалить образ Docker"
	@echo ""
	@printf '%b\n' "$(BLUE)Параметры: RAM=$(RAM) BOOT=$(BOOT) COMPRESS=$(COMPRESS) EDK2_BUILD=$(EDK2_BUILD) ESP_MB=$(ESP_MB) IMAGE_MB=$(IMAGE_MB)$(NC)"

# === Подготовка ===

# Исходники ровно тех версий, на которых проект проверен (configs/*-source.conf)
fetch-all: atf-fetch edk2-fetch
	@echo ""
	@$(MAKE) --no-print-directory atf-info edk2-info
	@echo ""
	@printf '%b\n' "$(GREEN)Исходники готовы.$(NC) Дальше:"
	@echo "  make atf-patches-apply-safe edk2-patches-apply-safe   # один раз после fetch"
	@echo "  make uefi-image                                        # сборка (нужен make docker-build)"

atf-fetch:
	@$(HOST_RUN)/fetch.sh atf

edk2-fetch:
	@$(HOST_RUN)/fetch.sh edk2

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
	echo "$$dir/series (порядок применения):"; \
	grep -v -E '^[[:space:]]*(#|$$)' $$dir/series | sed 's/^/  /'; \
	for p in $$dir/*.patch; do \
		grep -q -x -F "$$(basename $$p)" <(grep -v -E '^[[:space:]]*(#|$$)' $$dir/series) || \
			printf '%b\n' "$(YELLOW)  вне series (не применяется): $$(basename $$p)$(NC)"; \
	done

atf-patches-apply:
	@$(HOST_RUN)/apply-patches.sh atf

edk2-patches-apply:
	@$(HOST_RUN)/apply-patches.sh edk2

# «Безопасно» = сначала сбросить дерево, чтобы патчи легли на чистый коммит
atf-patches-apply-safe: atf-clean atf-patches-apply

edk2-patches-apply-safe: edk2-clean edk2-patches-apply

check-docker:
	@printf '%b\n' "$(BLUE)Проверка Docker...$(NC)"
	@if docker info >/dev/null 2>&1; then \
		printf '%b\n' "$(GREEN)✓$(NC) Docker запущен"; \
	else \
		printf '%b\n' "$(RED)✗$(NC) Docker не запущен или недоступен текущему пользователю"; \
		exit 1; \
	fi

check-structure:
	@printf '%b\n' "$(BLUE)Проверка структуры проекта...$(NC)"
	@ok=1; \
	for dir in configs patches/atf patches/edk2 scripts tools docs \
			edk2-mediatek/Platform/BananaPi/BPI-R4 edk2-mediatek/Silicon/MediaTek/MT7988; do \
		if [ -d "$$dir" ]; then printf '%b\n' "$(GREEN)✓$(NC) $$dir"; \
		else printf '%b\n' "$(RED)✗$(NC) $$dir — отсутствует"; ok=0; fi; \
	done; \
	for file in Makefile Dockerfile LICENSE README.md scripts/common.sh scripts/fetch.sh \
			configs/atf-source.conf configs/edk2-source.conf \
			patches/atf/series patches/edk2/series \
			edk2-mediatek/Platform/BananaPi/BPI-R4/BPI_R4.dsc \
			edk2-mediatek/Silicon/MediaTek/MT7988/MT7988.fdf; do \
		if [ -f "$$file" ]; then printf '%b\n' "$(GREEN)✓$(NC) $$file"; \
		else printf '%b\n' "$(RED)✗$(NC) $$file — отсутствует"; ok=0; fi; \
	done; \
	echo ""; \
	for src in sources/atf sources/edk2; do \
		if [ -d "$$src/.git" ]; then printf '%b\n' "$(GREEN)✓$(NC) $$src загружен"; \
		else printf '%b\n' "$(YELLOW)⚠$(NC) $$src не загружен — make fetch-all"; fi; \
	done; \
	[ $$ok -eq 1 ]

# Статическая проверка платформы без сборки (требует sources/edk2)
preflight:
	@python3 tools/preflight.py

docker-build: check-docker
	@printf '%b\n' "$(BLUE)Сборка Docker образа $(IMAGE_NAME):$(IMAGE_TAG)...$(NC)"
	@docker build -t $(IMAGE_NAME):$(IMAGE_TAG) .
	@printf '%b\n' "$(GREEN)✓$(NC) Образ собран"

docker-shell: check-docker
	@printf '%b\n' "$(BLUE)Оболочка в контейнере сборки (проект смонтирован в /workspace)...$(NC)"
	@docker run --rm -it $(USER_OPTS) \
		-v $(PWD):/workspace \
		-e "WORKSPACE=/workspace" \
		$(IMAGE_NAME):$(IMAGE_TAG)

docker-clean:
	@printf '%b\n' "$(BLUE)Удаление Docker образа $(IMAGE_NAME):$(IMAGE_TAG)...$(NC)"
	@docker rmi $(IMAGE_NAME):$(IMAGE_TAG) 2>/dev/null || true
	@printf '%b\n' "$(GREEN)✓$(NC) Готово"

# === ATF: BL2 + BL31 + FIP ===

atf-build: check-docker atf-patches-apply
	@printf '%b\n' "$(BLUE)Сборка ATF: BOOT=$(BOOT) RAM=$(RAM) COMPRESS=$(COMPRESS)$(NC)"
	@$(DOCKER_RUN) -e BOOT=$(BOOT) -e RAM=$(RAM) -e COMPRESS=$(COMPRESS) \
		bash /workspace/scripts/build-atf.sh

# === EDK2: BL33 ===

edk2-build: check-docker edk2-patches-apply
	@printf '%b\n' "$(BLUE)Сборка EDK2: EDK2_BUILD=$(EDK2_BUILD)$(NC)"
	@$(DOCKER_RUN) -e EDK2_BUILD=$(EDK2_BUILD) \
		bash /workspace/scripts/build-edk2.sh

# === Образ SD ===

create-sd-image: check-docker
	@printf '%b\n' "$(BLUE)Образ SD: RAM=$(RAM) ESP_MB=$(ESP_MB) IMAGE_MB=$(IMAGE_MB) COMPRESS=$(COMPRESS)$(NC)"
	@$(DOCKER_RUN) -e RAM=$(RAM) -e BOOT=$(BOOT) -e ESP_MB=$(ESP_MB) -e IMAGE_MB=$(IMAGE_MB) -e COMPRESS=$(COMPRESS) \
		bash /workspace/scripts/create-sd-image.sh

# Всё сразу: EDK2 (BL33) → ATF с этим BL33 → образ SD.
#
# edk2-build стоит первым намеренно: atf-build не зависит от EDK2 сам по себе,
# иначе uefi-image собрал бы ATF из устаревшего BL33_AP_UEFI.Fv. Не запускать
# с -j: порядок prerequisite'ов гарантируется только у последовательного make.
.PHONY: check-sdmmc-boot
check-sdmmc-boot:
	@[ "$(BOOT)" = "sdmmc" ] || { \
		echo "uefi-image собирает образ SD-карты: BOOT должен быть sdmmc (получено $(BOOT))" >&2; \
		echo "Для другого устройства: make atf-build BOOT=... — BL2/FIP в output/atf/" >&2; exit 1; }

uefi-image: check-sdmmc-boot edk2-build atf-build create-sd-image
	@printf '%b\n' "$(GREEN)✓$(NC) Готово:"
	@ls -lh output/images/*.img 2>/dev/null | tail -1

clean-images:
	@printf '%b\n' "$(BLUE)Удаление образов SD...$(NC)"
	@rm -f output/images/*.img output/images/*.img.xz output/images/*.img.sha256
	@printf '%b\n' "$(GREEN)✓$(NC) Образы удалены"

image-info:
	@printf '%b\n' "$(BLUE)=== Образы SD (output/images) ===$(NC)"
	@ls -lh output/images/* 2>/dev/null || echo "  Нет образов — make uefi-image"
	@echo ""
	@printf '%b\n' "$(BLUE)=== BL2 / FIP (output/atf) ===$(NC)"
	@ls -lh output/atf/* 2>/dev/null || echo "  Нет — make atf-build"
	@echo ""
	@printf '%b\n' "$(BLUE)=== BL33 (output/edk2) ===$(NC)"
	@ls -lh output/edk2/*.Fv 2>/dev/null || echo "  Нет — make edk2-build"
