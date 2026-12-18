import { Injectable, computed, inject, signal } from '@angular/core';

import { PublishEndpoint } from './publish.model';
import { PublishStore } from './publish.store';

export interface PublishState {
  items: PublishEndpoint[];
  loading: boolean;
  error: string | null;
}

@Injectable({ providedIn: 'root' })
export class PublishVm {
  private readonly store = inject(PublishStore);

  readonly search = signal('');

  readonly state = computed<PublishState>(() => {
    const q = this.search().trim().toLowerCase();
    const items = this.store.endpoints();
    return {
      items: !q
        ? items
        : items.filter((e) =>
            e.Distribution.toLowerCase().includes(q) ||
            e.Prefix.toLowerCase().includes(q) ||
            e.Sources?.some((s) => s.Name.toLowerCase().includes(q))),
      loading: this.store.loading(),
      error: this.store.error()
    };
  });

  load(): void {
    this.store.load();
  }

  publishSnapshot(snapshot: string, distribution: string, component: string, archs: string[], sign: boolean, onDone: () => void): void {
    this.store.publishSnapshot(snapshot, distribution, component, archs, sign, onDone);
  }

  update(prefix: string, distribution: string): void {
    this.store.update(prefix, distribution);
  }

  switch(prefix: string, distribution: string, snapshot: string, component: string, onDone: () => void): void {
    this.store.switch(prefix, distribution, snapshot, component, onDone);
  }

  drop(prefix: string, distribution: string): void {
    this.store.drop(prefix, distribution);
  }
}
