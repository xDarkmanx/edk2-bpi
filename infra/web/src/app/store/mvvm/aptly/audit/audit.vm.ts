import { Injectable, computed, effect, inject, signal } from '@angular/core';
import { finalize } from 'rxjs';

import { AuditEntry, AuditProxy } from './audit.proxy';

@Injectable({ providedIn: 'root' })
export class AuditVm {
  private readonly proxy = inject(AuditProxy);

  private readonly _entries = signal<AuditEntry[]>([]);
  private readonly _loading = signal(false);
  private readonly _error = signal<string | null>(null);

  readonly search = signal('');

  // ── Пагинация (client-side): таблице отдаём срез страницы ──
  readonly page = signal(1);
  readonly pageSize = signal(50);

  /** Отфильтрованное поиском — источник общему счётчику dtTotal. */
  private readonly filtered = computed(() => {
    const q = this.search().trim().toLowerCase();
    const items = this._entries();
    if (!q) {
      return items;
    }
    return items.filter((e) =>
      e.login.toLowerCase().includes(q) ||
      e.path.toLowerCase().includes(q) ||
      e.method.toLowerCase().includes(q) ||
      String(e.status).includes(q));
  });

  readonly total = computed(() => this.filtered().length);

  /** Текущая страница: срез для afr-datatable. */
  private readonly paged = computed(() => {
    const size = this.pageSize();
    const start = (this.page() - 1) * size;
    return this.filtered().slice(start, start + size);
  });

  readonly state = computed(() => ({
    items: this.paged(),
    total: this.total(),
    loading: this._loading(),
    error: this._error()
  }));

  constructor() {
    // Новый поиск сбрасывает на первую страницу.
    effect(() => {
      this.search();
      this.page.set(1);
    });
  }

  load(): void {
    this._loading.set(true);
    this._error.set(null);
    this.proxy.list()
      .pipe(finalize(() => this._loading.set(false)))
      .subscribe({
        next: (entries) => this._entries.set(entries ?? []),
        error: () => this._error.set('Не удалось загрузить журнал')
      });
  }

  onPage(n: number): void {
    this.page.set(n);
  }

  onPageSize(n: number): void {
    this.pageSize.set(n);
    this.page.set(1);
  }
}
