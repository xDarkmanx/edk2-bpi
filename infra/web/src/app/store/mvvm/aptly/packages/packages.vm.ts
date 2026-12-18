import { Injectable, computed, inject, signal } from '@angular/core';

import { PackageRow } from './packages.model';
import { PackagesStore } from './packages.store';

export interface PackagesState {
  repo: string;
  items: PackageRow[];
  loading: boolean;
  error: string | null;
}

@Injectable({ providedIn: 'root' })
export class PackagesVm {
  private readonly store = inject(PackagesStore);

  readonly search = signal('');

  readonly state = computed<PackagesState>(() => {
    const q = this.search().trim().toLowerCase();
    const items = this.store.rows();
    return {
      repo: this.store.repo(),
      items: !q
        ? items
        : items.filter((p) =>
            p.name.toLowerCase().includes(q) ||
            p.version.toLowerCase().includes(q) ||
            p.arch.toLowerCase().includes(q)),
      loading: this.store.loading(),
      error: this.store.error()
    };
  });

  load(repo: string): void {
    this.store.load(repo);
  }

  remove(repo: string, refs: string[]): void {
    this.store.remove(repo, refs);
  }
}
