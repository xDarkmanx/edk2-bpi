import { Injectable, computed, inject } from '@angular/core';

import { AptlyStorageInfo, SystemStore } from './system.store';

@Injectable({ providedIn: 'root' })
export class SystemVm {
  private readonly store = inject(SystemStore);

  readonly version = this.store.version;

  readonly storage = computed<AptlyStorageInfo | null>(() => this.store.storage());

  /** МБ aptly → ГБ для отображения. */
  readonly storageGb = computed(() => {
    const s = this.store.storage();
    if (!s) {
      return null;
    }
    return {
      total: (s.Total / 1024).toFixed(1),
      free: (s.Free / 1024).toFixed(1),
      usedPercent: Math.round(s.PercentFull)
    };
  });

  loadVersion(): void {
    this.store.loadVersion();
  }

  loadStorage(): void {
    this.store.loadStorage();
  }
}
