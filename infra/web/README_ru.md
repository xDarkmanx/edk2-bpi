# infra — веб-панель

[English](README.md) | Русская версия

Angular-фронтенд панели aptly (см. `../README_ru.md`): репозитории, загрузка, снапшоты,
публикация, ключи подписи, пользователи и токены, аудит. Общается с гейтвеем `aptly-gw`
через `/api/*`.

## Требования

- Node.js LTS (24.x) с npm.

## Разработка

```bash
npm install
npm start          # dev-сервер на http://localhost:4200, /api проксируется на 127.0.0.1:8081
npm run build      # прод-сборка в dist/web/browser (её использует caddy/Dockerfile)
npm run lint
```

Цель dev-прокси задаётся в `proxy.conf.js`. При стеке, запущенном через `docker compose`,
гейтвей уже слушает на `127.0.0.1:8081`.
