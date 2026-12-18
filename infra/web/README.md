# gitvec — Web (фронтенд)

Веб-интерфейс платформы **gitvec** — распределённого хранилища Git-объектов.
UI-референс — Gitea (палитра sky/slate, layout с navbar + secondary-nav).

## Технологии

| Слой | Технология |
| --- | --- |
| Фреймворк | Angular 22 (standalone, signal-based) |
| Change Detection | Zoneless (`provideZonelessChangeDetection`) |
| Стили | Tailwind CSS v4 + SCSS |
| Иконки | FontAwesome (angular-fontawesome) |
| Состояние | MVVM: Proxy → Store → ViewModel → View |
| Сеть | HttpClient (REST) + socket.io-client (WS) |
| Линт | ESLint 10 + angular-eslint + typescript-eslint |
| Формат | Prettier |
| Тесты | Vitest + jsdom |

## Требования

- **Node.js** — LTS-ветка (24.x). Нечётные/превью-версии не поддерживаются Angular CLI.
- **npm** — из комплекта Node или глобально.

## Установка

```bash
npm install
```

## Разработка

```bash
npm start
```

Dev-сервер поднимается на `http://localhost:4200/`.
Прокси до бэкенда настраивается в `proxy.conf.json`:

```json
{
  "/api":          { "target": "http://127.0.0.1:3000", "changeOrigin": true },
  "/ws/socket.io": { "target": "ws://127.0.0.1:3000",   "ws": true, "changeOrigin": true }
}
```

HMR включён по умолчанию — изменения подхватываются автоматически.

## Сборка

```bash
npm run build              # production (dist/)
npm run watch              # development-сборка с отслеживанием
```

Бюджеты production-сборки (см. `angular.json`):

| Тип | Warning | Error |
| --- | --- | --- |
| Initial bundle | 500 kB | 1 MB |
| Component style | 4 kB | 8 kB |

## Линт и форматирование

```bash
npm run lint               # ESLint (*.ts + *.html)
npx prettier --write .     # форматирование
```

## Тесты

```bash
npm test                   # Vitest (unit)
```

## Структура проекта

```text
src/
├── app/                    # Application shell
│   ├── app.ts             #   корневой компонент (afr-root)
│   ├── app.config.ts      #   провайдеры (zoneless, router, http, интерсепторы)
│   ├── app.routes.ts      #   верхний уровень роутинга
│   ├── layout/            #   layouts (navbar, secondary-nav, footer, auth)
│   ├── pages/             #   страницы (home, profile, settings, auth, ...)
│   └── store/             #   MVVM-слой приложения (app/auth/ws/sidebar)
├── libs/                   # Переиспользуемая библиотека
│   ├── components/         #   UI-примитивы с префиксом afr- (avatar, button, ...)
│   ├── common/             #   базовые модели, мета-данные, иконки
│   ├── store/              #   MVVM-ядро (AfrStore, AfrStorageStore, прокси)
│   ├── pipes/              #   пайпы
│   ├── validators/         #   валидаторы форм
│   └── environment/        #   конфигурация окружения (dev/prod)
├── styles.scss             # глобальные стили (Tailwind v4)
├── main.ts                 # bootstrap
└── index.html
```

## Архитектура — MVVM

```text
View (component)
  ↓ читает computed-сигналы
ViewModel (AppVm, ...)
  ↓ оркестрирует
Store (AuthStore, AppStore, ...)
  ↓ signal()/set()/patch()
Proxy (AuthProxy, AppProxy, ...)
  ↓ HTTP / localStorage / WebSocket
```

### Ключевые паттерны

- **Zoneless** — без `zone.js`; change detection запускается сигналами, событиями и `effect()`.
- **Signal-based state** — `signal()`, `computed()`, `effect()`; нет `BehaviorSubject` в UI-слое.
- **Storage-persisted signals** — `AfrStorageStore` синхронизирует сигнал с `localStorage` (ключи с префиксом `afr:`); восстановление синхронное при конструировании.
- **Standalone components** — без `NgModule`; импорты инлайн в `@Component.imports`.
- **Префикс компонентов** — `afr` (селекторы `afr-*`).

## Контакты

Репозиторий: `gitvec`. ТЗ проекта — в корневом `README.md`.
