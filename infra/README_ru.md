# infra — APT-сервер репозитория (и будущий сервер HTTP Boot)

[English](README.md) | Русская версия

Самодельный Debian-репозиторий на [aptly](https://www.aptly.info/) с веб-панелью: место, где
публикуются пакеты Netrix (ядро, прошивки, `netrix-confd`, `netrix-dp`, …) и откуда их берут
платы и установленные системы. Этот же веб-сервер позже будет раздавать файлы HTTP Boot
(GRUB установщика, ядро, initrd, preseed). Любой может поднять у себя точно такой же стек
для собственного репозитория — для этого каталог и лежит в репозитории.

```
            ┌───────────────────────────── хост ─────────────────────────────┐
 :80/:443 ──► caddy ──► /repo/*      публикация aptly   (data/aptly/public)  │
            │        ──► /api/*       aptly-gw  ──► REST API aptly  :8080    │
            │        ──► /*           панель (Angular, статика)              │
            └────────────────────────────────────────────────────────────────┘
              aptly :8080 и aptly-gw :8081 доступны только на 127.0.0.1
```

| Сервис | Образ | Что делает | Состояние |
|---|---|---|---|
| `aptly` | `netrix/aptly` | менеджер репозитория (пакеты, снапшоты, публикация, подпись) | `data/aptly` — база, пул пакетов, **GPG-ключи** (`gnupg/`), `public/` |
| `aptly-gw` | `netrix/aptly-gw` | Go-гейтвей перед API aptly: логины, API-токены, пользователи, управление GPG-ключами, аудит, лимит тела запроса | `data/backend/backend.db` (SQLite) |
| `caddy` | `netrix/aptly-caddy` | панель, `/api/*` → гейтвей, `/repo/*` → публикация; HTTPS через Let's Encrypt при заданном домене | тома caddy (сертификаты) |

## Требования

- Linux-хост с Docker и Compose v2, свободные порты 80 и 443;
- доменное имя — необязательно: без него стек работает по обычному HTTP на :80;
- около 2 ГиБ под образы плюс место под пакеты.

## Быстрый старт

```bash
git clone https://github.com/xDarkmanx/edk2-bpi.git
cd edk2-bpi
make infra-up           # диры данных, .env с генерированным ADMIN_PASS, образы, запуск
```

`make infra-build` делает то же без запуска (создаёт диры данных, `.env` и образы);
`make infra-down`, `infra-logs`, `infra-ps`, `infra-clean` — остальное. Под капотом
обычный Docker Compose, вручную тоже работает:

```bash
cd infra
cp .env.example .env
$EDITOR .env            # ADMIN_PASS обязателен; SITE_ADDRESS / ACME_EMAIL — для домена
docker compose up -d --build
```

Откройте `http://<хост>/` (или `https://<домен>/`) и войдите как `ADMIN_USER` / `ADMIN_PASS`.
Учётная запись создаётся, когда база гейтвея пуста, то есть при самом первом запуске; последующие
изменения `ADMIN_*` в `.env` её не сбрасывают (меняйте пароль на странице профиля или через админа).

### `.env`

| Переменная | По умолчанию | Значение |
|---|---|---|
| `SITE_ADDRESS` | `:80` | адрес сайта для Caddy. `:80` — обычный HTTP (LAN); `apt.example.com` — HTTPS через Let's Encrypt |
| `ACME_EMAIL` | `admin@localhost` | e-mail для Let's Encrypt |
| `ADMIN_USER` | `admin` | первая учётная запись |
| `ADMIN_PASS` | — (обязательно) | её пароль |

`.env` и `data/` не находятся в git.

## Публикация репозитория из панели

1. **Keys → Generate** — GPG-ключ. Всё опубликованное подписывается им; клиенты доверяют
   ему через его публичную часть.
2. **Repos** — создать локальный репозиторий, например `netrix` (пакеты `.deb` и `.udeb`,
   последние — для debian-installer).
3. **Upload** — загрузить пакеты и добавить их в репозиторий.
4. **Snapshots** — сделать снимок репозитория (публикация идёт из снимков, поэтому опубликованный
   дистрибутив не меняется за спиной у клиентов).
5. **Publish** — опубликовать снимок: префикс по умолчанию (`.`), дистрибутив, например `trixie`,
   компонент `main`, архитектура `arm64`. С префиксом по умолчанию файлы попадают в
   `data/aptly/public/dists/…` и `pool/…`, их Caddy раздаёт под `/repo/`.

Повторяйте 3–5 для каждого выпуска; **Publish → update** переключает дистрибутив на новый снимок.

## Настройка клиентов

Экспортируйте публичный ключ (Keys → экспорт или через API ниже), затем на целевой системе:

```bash
install -m 0644 netrix-archive-key.asc /etc/apt/trusted.gpg.d/
echo "deb [signed-by=/etc/apt/trusted.gpg.d/netrix-archive-key.asc] http://<хост>/repo trixie main" \
    > /etc/apt/sources.list.d/netrix.list
apt update
```

Для debian-installer тот же репозиторий описывается в preseed
(`apt-setup/local0/repository`, `apt-setup/local0/key`).

## API и автоматизация

Всё под `/api/` — это [REST API aptly](https://www.aptly.info/doc/api/), доступный с учётными
данными панели. Гейтвей добавляет `/api/auth/*`:

| Эндпоинт | Кто | Что |
|---|---|---|
| `POST /api/auth/login`, `POST /api/auth/logout`, `GET /api/auth/me` | все | сессия (cookie) |
| `GET/POST /api/auth/tokens`, `DELETE /api/auth/tokens/{id}` | любой пользователь | API-токены для скриптов и CI |
| `GET /api/auth/users` … `DELETE /api/auth/users/{login}` | admin | пользователи и роли |
| `POST /api/auth/gpg/generate`, `GET /api/auth/gpg/keys`, `GET /api/auth/gpg/keys/{id}/export`, `DELETE …/{id}` | admin | ключи подписи; `export` отдаёт публичный ключ |
| `GET /api/auth/audit` | admin | журнал аудита (кто, метод, путь, статус) |

Роли: `admin` — всё; `viewer` — только чтение (`GET`).

```bash
TOKEN=…   # создаётся в панели: Профиль → токены
curl -s -H "Authorization: Bearer $TOKEN" https://<хост>/api/publish | jq
```

Разовые команды aptly на хосте:

```bash
docker compose run --rm aptly repo list
docker compose run --rm aptly publish list
```

## Эксплуатация

- Журналы: `docker compose logs -f caddy` (или `aptly`, `backend`).
- Обновление: `git pull && make infra-up` (или `docker compose up -d --build` в `infra/`).
- **Резервная копия `data/aptly`** (база, пул и приватные GPG-ключи — без них подписи опубликованного
  не воспроизвести) и `data/backend` (пользователи, токены, аудит). `data/aptly/public` можно
  переопубликовать из базы.
- Репозиторий публичный по задумке (`/repo/*` без аутентификации); панель и API — нет.

## Установщик: Debian с ядром платы

Установщик — это ISO Debian netinst со своим ядром внутри. Контейнер `installer` собирает
это ядро из исходников (кросс-компилятор, дерево примонтировано только для чтения, сборка
вне дерева) и делает ISO из ISO Debian того же релиза: ядро кладётся в `install.a64/`,
модули ядра дописываются в initrd debian-installer ещё одним cpio-архивом, первый пункт
меню GRUB — установка через последовательную консоль `ttyS0`. В конфигурацию ядра
включаются EFI (заглушка, сервисы времени выполнения, efivars — установщик работает
под UEFI и ставит GRUB), iso9660 (он монтирует свой носитель), SCSI CD (образ El Torito
носителя в ридере карт — это `/dev/sr0`) и device-mapper. Пути — в `.env` (`KERNEL_SRC`,
`KERNEL_CONFIG`, `DEBIAN_ISO`).

Архив модулей начинается с `lib/modules` и никогда не несёт сам `lib`: initrd Debian
сделан в разметке merged-usr (`lib -> usr/lib`), а ядро заменяет симлинк каталогом с тем
же именем, если тот приходит из архива, — вместе со ссылкой пропадает динамический
загрузчик `/lib/ld-linux-aarch64.so.1`, и `/init` падает с `-2`.
`installer/check-initrd.py` распаковывает initrd по правилам ядра и проверяет цепочку `/init`:
`python3 installer/check-initrd.py data/installer/out/initrd-<ver>.gz <ver>`.

**Установщик получает порты RJ45, а не SFP+.** В mainline-драйвере нет USXGMII-PCS для XGMAC
MT7988 и USXGMII не входит в список интерфейсов этих MAC: при включённых MAC SFP+ (`gmac1`,
`gmac2`) `phylink_create()` падает, и контроллер целиком не зондится. Сборка кладёт оверлеи
из `installer/overlays/` (`mtk-mainline-no-sfp` выключает оба MAC) в EFI-образ ISO как
`\dtb\overlays\*.dtbo`: прошивка платы применяет их к своему DTB при запуске образа с этой
файловой системы, поэтому ядро установщика видит четыре порта RJ45 встроенного свитча как
порты DSA, а система платы сохраняет порты SFP+ со своим драйвером.

```bash
docker compose run --rm installer             # ядро, затем ISO
STAGE=iso docker compose run --rm installer   # только ISO из уже собранного ядра
```

Результаты в `data/installer/out/`: `vmlinuz-<ver>`, `config-<ver>`, `dtb/`,
`modules-<ver>.tar.xz`, `initrd-<ver>.gz` (initrd с модулями — он же и для HTTP Boot),
`linux-image-<ver>_*.deb` для репозитория и `netrix-<ver>-<release>-arm64-netinst.iso`.
Кэш компилятора лежит в томе `installer_ccache`, пересборка занимает минуты.

## HTTP Boot

Caddy раздаёт `/boot/` из `data/boot/` тем же сайтом, что и панель. У UEFI-клиента нет TLS,
и он не ходит по редиректам, поэтому эти файлы должны оставаться на обычном HTTP: когда
стек переедет на домен с HTTPS, порт 80 нужно оставить за `/boot/` (без автоматического
редиректа на HTTPS).

| Путь | Что |
|---|---|
| `data/boot/grub/bootaa64.efi` | образ GRUB со встроенной конфигурацией. Прошивка стартует отсюда: `http://<хост>/boot/grub/bootaa64.efi` |
| `data/boot/installer/` | ядро и initrd установщика, их загружает GRUB |
| `data/boot/preseed/preseed.cfg` | ответы debian-installer |

`make infra-build` создаёт диры и кладёт `README.txt` в `data/boot/`; сами файлы туда кладут
вручную или сборкой установщика. Установщик должен работать на ядре Netrix (в стоковом ядре
Debian нет драйверов MT7988), поэтому в репозитории лежат и `.udeb` ядра для debian-installer.

## Лицензия

MIT, см. [LICENSE](LICENSE).
