# infra — APT repository server (and the future HTTP Boot server)

English | [Русская версия](README_ru.md)

A self-hosted [aptly](https://www.aptly.info/) Debian repository with a web panel:
the place where the Netrix packages (kernel, firmware, `netrix-confd`, `netrix-dp`, …)
are published and from where boards and installed systems take them. The same web
server will later hand out the HTTP Boot files (installer GRUB, kernel, initrd,
preseed). Anyone can raise an identical stack for their own repository — that is
what this directory is for.

```
            ┌───────────────────────────── host ─────────────────────────────┐
 :80/:443 ──► caddy ──► /repo/*      aptly publication   (data/aptly/public)  │
            │        ──► /api/*       aptly-gw  ──► aptly REST API  :8080      │
            │        ──► /*           panel (Angular, static)                 │
            └────────────────────────────────────────────────────────────────┘
              aptly :8080 and aptly-gw :8081 are bound to 127.0.0.1 only
```

| Service | Image | What it does | State |
|---|---|---|---|
| `aptly` | `netrix/aptly` | repository manager (packages, snapshots, publishing, signing) | `data/aptly` — database, package pool, **GPG keys** (`gnupg/`), `public/` |
| `aptly-gw` | `netrix/aptly-gw` | Go gateway in front of the aptly API: logins, API tokens, users, GPG key management, audit log, body size limit | `data/backend/backend.db` (SQLite) |
| `caddy` | `netrix/aptly-caddy` | the panel, `/api/*` → gateway, `/repo/*` → publication; HTTPS through Let's Encrypt when a domain is set | caddy volumes (certificates) |

## Requirements

- Linux host with Docker and Compose v2, ports 80 and 443 free;
- a domain name — optional: without it the stack serves plain HTTP on :80;
- about 2 GiB of disk for the images plus space for the packages.

## Quick start

```bash
git clone https://github.com/xDarkmanx/edk2-bpi.git
cd edk2-bpi
make infra-up           # data directories, .env with a generated ADMIN_PASS, images, start
```

`make infra-build` does the same without starting (creates the data directories, `.env`
and the images); `make infra-down`, `infra-logs`, `infra-ps`, `infra-clean` are the rest.
Everything is plain Docker Compose, so it works by hand too:

```bash
cd infra
cp .env.example .env
$EDITOR .env            # ADMIN_PASS is mandatory; SITE_ADDRESS / ACME_EMAIL for a domain
docker compose up -d --build
```

Open `http://<host>/` (or `https://<domain>/`) and log in as `ADMIN_USER` /
`ADMIN_PASS`. The account is created when the gateway database is empty, i.e. on
the very first start; later changes of `ADMIN_*` in `.env` do not reset it
(use the profile page or an admin account instead).

### `.env`

| Variable | Default | Meaning |
|---|---|---|
| `SITE_ADDRESS` | `:80` | Caddy site address. `:80` — plain HTTP (LAN); `apt.example.com` — HTTPS through Let's Encrypt |
| `ACME_EMAIL` | `admin@localhost` | e-mail for Let's Encrypt |
| `ADMIN_USER` | `admin` | first account |
| `ADMIN_PASS` | — (mandatory) | its password |

`.env` and `data/` are not tracked by git.

## Publishing a repository from the panel

1. **Keys → Generate** — a GPG key. Everything published is signed with it;
   clients trust it through its public part.
2. **Repos → create** a local repository, e.g. `netrix` (`.deb` and `.udeb`
   packages, the latter for debian-installer).
3. **Upload** the packages and add them to the repository.
4. **Snapshots** — create a snapshot of the repository (publishing works from
   snapshots, so a published distribution never changes behind the clients' back).
5. **Publish** the snapshot: default prefix (`.`), distribution e.g. `trixie`,
   component `main`, architecture `arm64`. With the default prefix the files land
   in `data/aptly/public/dists/…` and `pool/…`, which Caddy hands out under `/repo/`.

Repeat 3–5 for every release; **Publish → update** switches a distribution to a
new snapshot.

## Client setup

Export the public key (Keys → export, or the API below), then on the target system:

```bash
install -m 0644 netrix-archive-key.asc /etc/apt/trusted.gpg.d/   # or apt-key-less, see below
echo "deb [signed-by=/etc/apt/trusted.gpg.d/netrix-archive-key.asc] http://<host>/repo trixie main" \
    > /etc/apt/sources.list.d/netrix.list
apt update
```

For debian-installer the same repository is described in the preseed
(`apt-setup/local0/repository`, `apt-setup/local0/key`).

## API and automation

Everything under `/api/` is the [aptly REST API](https://www.aptly.info/doc/api/),
reached with the panel credentials. The gateway adds `/api/auth/*`:

| Endpoint | Who | What |
|---|---|---|
| `POST /api/auth/login`, `POST /api/auth/logout`, `GET /api/auth/me` | everyone | session cookie |
| `GET/POST /api/auth/tokens`, `DELETE /api/auth/tokens/{id}` | any user | API tokens for scripts and CI |
| `GET /api/auth/users` … `DELETE /api/auth/users/{login}` | admin | users and roles |
| `POST /api/auth/gpg/generate`, `GET /api/auth/gpg/keys`, `GET /api/auth/gpg/keys/{id}/export`, `DELETE …/{id}` | admin | signing keys; `export` gives the public key |
| `GET /api/auth/audit` | admin | audit log (who, method, path, status) |

Roles: `admin` — everything; `viewer` — read-only (`GET`).

```bash
TOKEN=…   # created in the panel: Profile → tokens
curl -s -H "Authorization: Bearer $TOKEN" https://<host>/api/publish | jq
```

Ad-hoc aptly CLI on the host:

```bash
docker compose run --rm aptly repo list
docker compose run --rm aptly publish list
```

## Operations

- Logs: `docker compose logs -f caddy` (or `aptly`, `backend`).
- Upgrade: `git pull && make infra-up` (or `docker compose up -d --build` in `infra/`).
- **Backup `data/aptly`** (database, pool and the private GPG keys — without them
  the published signatures cannot be reproduced) and `data/backend` (users, tokens,
  audit). `data/aptly/public` can be re-published from the database.
- The repository is public by design (unauthenticated `/repo/*`); the panel and the
  API are not.

## Installer: Debian with the kernel of the board

The installer is the Debian netinst ISO with the own kernel inside. The `installer`
container builds that kernel from the sources (cross compiler, the tree is mounted
read-only and built out of the tree) and makes the ISO from the Debian ISO of the same
release: the kernel goes into `install.a64/`, the modules of the kernel are appended to
the initrd of debian-installer as one more cpio archive, the first entry of the GRUB menu
installs over the serial console `ttyS0`. The kernel configuration gets EFI (the stub, the
runtime services, efivars — the installer runs under UEFI and installs GRUB), iso9660 (it
mounts its own media), the SCSI CD (the El Torito image of the media in the card reader
is `/dev/sr0`) and device-mapper switched on. The paths are in `.env` (`KERNEL_SRC`,
`KERNEL_CONFIG`, `DEBIAN_ISO`).

The archive of the modules starts at `lib/modules` and never carries `lib` itself: the
initrd of Debian is of the merged-usr layout (`lib -> usr/lib`), and the kernel replaces
a symlink with a directory of the same name coming from an archive — the dynamic loader
`/lib/ld-linux-aarch64.so.1` disappears with the link and `/init` fails with `-2`.
`installer/check-initrd.py` unpacks the initrd with the rules of the kernel and
resolves the chain of `/init`:
`python3 installer/check-initrd.py data/installer/out/initrd-<ver>.gz <ver>`.

**The installer gets the RJ45 ports, not SFP+.** The mainline driver has no USXGMII
PCS for the XGMAC of the MT7988 and does not list USXGMII among the interfaces of
these MACs: with the SFP+ MACs (`gmac1`, `gmac2`) enabled, `phylink_create()` fails
and the whole controller does not probe. The build puts the overlays of
`installer/overlays/` (`mtk-mainline-no-sfp` disables the two MACs) into the EFI
image of the ISO as `\dtb\overlays\*.dtbo`: the firmware of the board applies them
to its DTB when it starts an image from that file system, so the installer kernel
sees the four RJ45 ports of the built-in switch as DSA ports, and the system of
the board keeps the SFP+ ports with its own driver.

```bash
docker compose run --rm installer             # the kernel, then the ISO
STAGE=iso docker compose run --rm installer   # the ISO alone, from the kernel built before
```

Results in `data/installer/out/`: `vmlinuz-<ver>`, `config-<ver>`, `dtb/`,
`modules-<ver>.tar.xz`, `initrd-<ver>.gz` (the initrd with the modules — the same file
serves HTTP Boot), `linux-image-<ver>_*.deb` for the repository and
`netrix-<ver>-<release>-arm64-netinst.iso`. The compiler cache lives in the volume
`installer_ccache`, so a rebuild takes minutes.

## HTTP Boot

Caddy serves `/boot/` from `data/boot/` on the same site as the panel. The UEFI client
has no TLS and follows no redirects, so these files must stay on plain HTTP: when the
stack moves to a domain and HTTPS, port 80 is kept for `/boot/` (no automatic redirect
to HTTPS).

| Path | What |
|---|---|
| `data/boot/grub/bootaa64.efi` | GRUB image with its configuration built in. The firmware starts here: `http://<host>/boot/grub/bootaa64.efi` |
| `data/boot/installer/` | kernel and initrd of the installer, loaded by GRUB |
| `data/boot/preseed/preseed.cfg` | the answers of debian-installer |

`make infra-build` creates the directories and writes a `README.txt` into `data/boot/`;
the files themselves are put there by hand or by the build of the installer. The installer
has to run the Netrix kernel (the stock Debian kernel has no MT7988 drivers), which is why
the repository also carries the kernel `.udeb`s for debian-installer.

## License

MIT, see [LICENSE](LICENSE).
