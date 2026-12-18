// services/window.service.ts
import {
  Injectable,
  signal,
  computed,
  Signal
} from "@angular/core";

import { WindowState } from "../models/window.model";

@Injectable({
  providedIn: 'root'
})
export class WindowService {
  // TODO [ARCHITECTURE]: AfrWindow остается "глупым" (stateless/presentational).
  // 1. Компонент НЕ управляет состоянием окон (позиция, zIndex, фокус, табы).
  // 2. Компонент НЕ импортирует этот сервис напрямую.
  // 3. Компонент только получает данные через input() и эмитит события через output().
  // 4. Вся оркестрация выносится в ViewModel (MapVm, SettingsVm и т.д.).
  // 5. Персистентность подключается на уровне VM через exportState()/importState().
  // -----------------------------------------------------------

  // ── Внутренний стейт ─────────────────────────────────────
  #windows = signal<Map<string | number, WindowState>>(new Map());
  #lastFocusedId = signal<string | number | null>(null);

  // ── Публичный readonly API ────────────────────────────────
  readonly windows = this.#windows.asReadonly();
  readonly lastFocusedId = this.#lastFocusedId.asReadonly();

  // ── Вычисляемый zIndex (без хранения в стейте) ───────────
  zIndexFor(id: string | number): Signal<number> {
    return computed(() =>
      this.#lastFocusedId() === id ? 9999 : 1000
    );
  }

  // ── Регистрация окна ─────────────────────────────────────
  register(id: string | number, state: Omit<WindowState, 'id'>): void {
    this.#windows.update(map => {
      const next = new Map(map);
      next.set(id, { id: id, ...state });
      return next;
    });
  }

  // ── Удаление окна ────────────────────────────────────────
  unregister(id: string | number): void {
    this.#windows.update(map => {
      const next = new Map(map);
      next.delete(id);
      return next;
    });
    if (this.#lastFocusedId() === id) {
      this.#lastFocusedId.set(null);
    }
  }

  // ── Обновление позиции ───────────────────────────────────
  updatePosition(id: string | number, x: number, y: number): void {
    this.#windows.update(map => {
      const next = new Map(map);
      const win = next.get(id);
      if (win) next.set(id, { ...win, x: x, y: y });
      return next;
    });
  }

  // ── Фокус: окно на передний план ─────────────────────────
  focus(id: string | number): void {
    this.#lastFocusedId.set(id);
  }

  // ── Обновление активной вкладки (для режима tabs) ────────
  updateActiveTab(id: string | number, tabId: string): void {
    this.#windows.update(map => {
      const next = new Map(map);
      const win = next.get(id);
      if (win) next.set(id, { ...win, activeTab: tabId });
      return next;
    });
  }

  // ── Утилита: экспорт состояния для персистентности ───────
  // Вызывающая сторона (VM/компонент) сама решает, как и где сохранять
  exportState(): { [key: string]: WindowState } {
    const obj: { [key: string]: WindowState } = {};
    this.#windows().forEach((state, key) => {
      obj[String(key)] = state;
    });
    return obj;
  }

  // ── Утилита: импорт состояния (например, при загрузке) ───
  importState(state: { [key: string]: WindowState }): void {
    const map = new Map<string | number, WindowState>();
    Object.entries(state).forEach(([key, value]) => {
      const id = /^\d+$/.test(key) ? Number(key) : key;
      map.set(id, value);
    });
    this.#windows.set(map);
  }
}
