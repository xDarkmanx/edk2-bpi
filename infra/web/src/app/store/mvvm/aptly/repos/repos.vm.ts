import { Injectable, computed, inject, signal } from '@angular/core';

import { AptlyRepo, AptlyRepoCreate } from './repos.model';
import { ReposStore } from './repos.store';

export interface ReposState {
  items: AptlyRepo[];
  loading: boolean;
  error: string | null;
}

@Injectable({ providedIn: 'root' })
export class ReposVm {
  private readonly store = inject(ReposStore);

  /** Локальный поиск: aptly /repos не умеет фильтры. */
  readonly search = signal('');

  readonly state = computed<ReposState>(() => {
    const q = this.search().trim().toLowerCase();
    const items = this.store.repos();
    return {
      items: !q
        ? items
        : items.filter((r) =>
            r.Name.toLowerCase().includes(q) ||
            (r.Comment ?? '').toLowerCase().includes(q) ||
            (r.DefaultDistribution ?? '').toLowerCase().includes(q)),
      loading: this.store.loading(),
      error: this.store.error()
    };
  });

  load(): void {
    this.store.load();
  }

  create(repo: AptlyRepoCreate, onDone: () => void): void {
    this.store.create(repo, onDone);
  }

  remove(name: string): void {
    this.store.remove(name);
  }
}
