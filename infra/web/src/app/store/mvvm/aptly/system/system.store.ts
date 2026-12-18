import { HttpClient } from '@angular/common/http';
import { Injectable, inject, signal } from '@angular/core';

import { environment } from '@afr/environment';

export interface AptlyStorageInfo {
  Total: number;
  Free: number;
  PercentFull: number;
}

@Injectable({ providedIn: 'root' })
export class SystemStore {
  private readonly http = inject(HttpClient);

  private readonly _version = signal('');
  private readonly _storage = signal<AptlyStorageInfo | null>(null);

  readonly version = this._version.asReadonly();
  readonly storage = this._storage.asReadonly();

  loadVersion(): void {
    this.http.get<{ Version: string }>(`${environment.api}/version`)
      .subscribe((v) => this._version.set((v.Version ?? '').trim()));
  }

  loadStorage(): void {
    this.http.get<AptlyStorageInfo>(`${environment.api}/storage`)
      .subscribe((s) => this._storage.set(s));
  }
}
