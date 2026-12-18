import { Injectable, computed, inject, signal } from '@angular/core';

import { Snapshot } from './snapshots.model';
import { SnapshotsStore } from './snapshots.store';

export interface SnapshotsState {
  items: Snapshot[];
  loading: boolean;
  error: string | null;
}

@Injectable({ providedIn: 'root' })
export class SnapshotsVm {
  private readonly store = inject(SnapshotsStore);

  readonly search = signal('');

  readonly state = computed<SnapshotsState>(() => {
    const q = this.search().trim().toLowerCase();
    const items = this.store.snapshots();
    return {
      items: !q
        ? items
        : items.filter((s) =>
            s.Name.toLowerCase().includes(q) ||
            (s.Description ?? '').toLowerCase().includes(q)),
      loading: this.store.loading(),
      error: this.store.error()
    };
  });

  load(): void {
    this.store.load();
  }

  createFromRepo(repo: string, name: string, description: string, onDone: () => void): void {
    this.store.createFromRepo(repo, name, description, onDone);
  }

  remove(name: string): void {
    this.store.remove(name);
  }
}
