# Панель: прод-сборка Angular + Caddy, раздающий её, API и apt-репозиторий.
FROM node:22-trixie AS panel
WORKDIR /src

# Сначала зависимости — слой кэшируется пока lock не меняется
COPY web/package.json web/package-lock.json ./
RUN npm ci

COPY web/ .
RUN npm run build

FROM caddy:2.10-alpine
LABEL netrix.stage=docker
LABEL org.opencontainers.image.title="netrix aptly caddy"
LABEL org.opencontainers.image.description="Static panel + /api gateway + apt repo file server"

COPY caddy/Caddyfile /etc/caddy/Caddyfile
COPY --from=panel /src/dist/web/browser /srv/panel
