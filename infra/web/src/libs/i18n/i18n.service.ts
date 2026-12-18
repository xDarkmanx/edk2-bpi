import { Injectable, signal, computed } from '@angular/core';

import { Lang, TranslationDict, TranslationValue } from './translations/en';

const STORAGE_KEY = 'gitvec.lang';
const DEFAULT_LANG: Lang = 'en';

/** Чанк переводов: компонент/домен владеет своими ключами на обоих языках. */
export interface I18nChunk {
  readonly en: TranslationDict;
  readonly ru: TranslationDict;
}

/**
 * Базовый чанк (common.*): общие кнопки/состояния, не принадлежит
 * ни одному компоненту — регистрируется самим сервисом при старте.
 */
const commonChunk: I18nChunk = {
  en: {
    'common.save': 'Save',
    'common.saving': 'Saving…',
    'common.cancel': 'Cancel',
    'common.delete': 'Delete',
    'common.create': 'Create',
    'common.add': 'Add',
    'common.remove': 'Remove',
    'common.clear': 'Clear',
    'common.loading': 'Loading…',
    'common.search': 'Search',
    'common.copy': 'Copy',
    'common.close': 'Close',
    'common.copied': 'Copied',
    'common.done': 'Done',
    'common.ok': 'OK',
    'common.confirm': 'Confirm',
    'common.edit': 'Edit',
    'common.private': 'Private',
    'common.empty': 'Empty',
    'common.no_data': 'No data',
    'common.prev_page': 'Previous page',
    'common.next_page': 'Next page',
    'common.action_failed': 'Action failed',
    'common.load_failed': 'Failed to load data',
    'common.user_type': 'Type',
    'common.visibility': 'Visibility',
    'common.role': 'Role',
    'common.view_all': 'View all',
    'common.admin_platform': 'Platform admin',
    'common.regular_user': 'User',
    'common.access_level': 'Access level',
    'common.prev': 'Previous',
    'common.next': 'Next',
    'pagination.nav': 'Pagination',
    'pagination.range': '{start}–{end} of {total}',
    'pagination.per_page': 'per page',
    'pagination.items': 'Items',
  },
  ru: {
    'common.save': 'Сохранить',
    'common.saving': 'Сохранение…',
    'common.cancel': 'Отмена',
    'common.delete': 'Удалить',
    'common.create': 'Создать',
    'common.add': 'Добавить',
    'common.remove': 'Убрать',
    'common.clear': 'Очистить',
    'common.loading': 'Загрузка…',
    'common.search': 'Поиск',
    'common.copy': 'Копировать',
    'common.close': 'Закрыть',
    'common.copied': 'Скопировано',
    'common.done': 'Готово',
    'common.ok': 'ОК',
    'common.confirm': 'Подтвердить',
    'common.edit': 'Изменить',
    'common.private': 'Private',
    'common.empty': 'Пусто',
    'common.no_data': 'Нет данных',
    'common.prev_page': 'Предыдущая страница',
    'common.next_page': 'Следующая страница',
    'common.action_failed': 'Действие не удалось',
    'common.load_failed': 'Не удалось загрузить данные',
    'common.user_type': 'Тип',
    'common.visibility': 'Видимость',
    'common.role': 'Роль',
    'common.view_all': 'Все',
    'common.admin_platform': 'Администратор платформы',
    'common.regular_user': 'Пользователь',
    'common.access_level': 'Уровень доступа',
    'common.prev': 'Назад',
    'common.next': 'Далее',
    'pagination.nav': 'Пагинация',
    'pagination.range': '{start}–{end} из {total}',
    'pagination.per_page': 'на странице',
    'pagination.items': 'Записей',
  },
};

@Injectable({ providedIn: 'root' })
export class I18nService {
  readonly #lang = signal<Lang>(this.readStored());
  readonly lang = this.#lang.asReadonly();

  /** Счётчик версий: любое registerChunk() инвалидирует #dict (реактивность). */
  readonly #version = signal(0);

  readonly #chunks = new Map<I18nChunk, string>();

  readonly #dict = computed(() => {
    this.#version();
    const en: TranslationDict = {};
    const ru: TranslationDict = {};
    for (const [chunk] of this.#chunks) {
      Object.assign(en, chunk.en);
      Object.assign(ru, chunk.ru);
    }
    return { en: en, ru: ru };
  });

  constructor() {
    this.registerChunk(commonChunk);
  }

  /**
   * Регистрация чанка переводов. Идемпотентно (повторная регистрация того же
   * объекта — no-op: HMR/strict-mode двойные инстансы). Коллизия ключей с
   * другим содержимым — console.warn в dev.
   */
  registerChunk(chunk: I18nChunk): void {
    if (this.#chunks.has(chunk)) return;

    const owner = chunkName(chunk);
    const enDict = this.#dict()[this.#lang() === 'ru' ? 'ru' : 'en'] ?? {};
    for (const [key, value] of Object.entries(chunk.en)) {
      const existing = enDict[key];
      if (existing !== undefined && JSON.stringify(existing) !== JSON.stringify(value)) {
        console.warn(`[i18n] key collision "${key}" (${owner}) — переопределяет уже зарегистрированное значение`);
      }
    }

    this.#chunks.set(chunk, owner);
    this.#version.update(v => v + 1);
  }

  t(key: string, params?: {[key: string]: string | number}): string {
    const lang = this.#lang();
    const dict = lang === 'ru' ? this.#dict().ru : this.#dict().en;
    const fallback = this.#dict().en;
    const raw: TranslationValue | undefined = dict[key] ?? fallback[key] ?? key;

    // Плюрализация: если значение — набор форм и в params есть count, выбираем
    // форму по категории Intl.PluralRules (one/few/many/other; CLDR внутри
    // браузера, данных правил тянуть не нужно). Обычные строки — как раньше.
    let str: string;
    if (typeof raw !== 'string') {
      const n = params && typeof params['count'] === 'number' ? params['count'] : 0;
      const category = new Intl.PluralRules(lang).select(n);
      str = raw[category] ?? raw.other ?? key;
    } else {
      str = raw;
    }

    if (params) {
      for (const [k, v] of Object.entries(params)) {
        str = str.replace(new RegExp(`\\{${k}\\}`, 'g'), String(v));
      }
    }

    return str;
  }

  setLang(lang: Lang): void {
    this.#lang.set(lang);
    try {
      localStorage.setItem(STORAGE_KEY, lang);
    } catch {
      // ignore
    }
  }

  toggleLang(): void {
    this.setLang(this.#lang() === 'en' ? 'ru' : 'en');
  }

  private readStored(): Lang {
    try {
      const stored = localStorage.getItem(STORAGE_KEY);
      if (stored === 'en' || stored === 'ru') return stored;
    } catch {
      // ignore
    }
    return DEFAULT_LANG;
  }
}

function chunkName(chunk: I18nChunk): string {
  const firstKey = Object.keys(chunk.en)[0] ?? '?';
  return firstKey.split('.')[0];
}
