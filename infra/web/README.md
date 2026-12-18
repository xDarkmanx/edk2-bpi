# infra — web panel

English | [Русская версия](README_ru.md)

Angular front end of the aptly panel (see `../README.md`): repositories,
uploads, snapshots, publishing, signing keys, users and tokens, audit log.
It talks to the `aptly-gw` gateway through `/api/*`.

## Requirements

- Node.js LTS (24.x) with npm.

## Development

```bash
npm install
npm start          # dev server on http://localhost:4200, /api proxied to 127.0.0.1:8081
npm run build      # production build into dist/web/browser (what caddy/Dockerfile uses)
npm run lint
```

The dev proxy target is set in `proxy.conf.js`. With the stack started by
`docker compose` the gateway already listens on `127.0.0.1:8081`.
