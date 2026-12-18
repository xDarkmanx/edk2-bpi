import { Injectable, inject, signal } from '@angular/core';
import { finalize } from 'rxjs';

import { ToastrService } from '@afr/components';

import { Snapshot } from './snapshots.model';
import { SnapshotsProxy } from './snapshots.proxy';

@Injectable({ providedIn: 'root' })
export class SnapshotsStore {
  private readonly proxy = inject(SnapshotsProxy);
  private readonly toastr = inject(ToastrService);

  private readonly _snapshots = signal<Snapshot[]>([]);
  private readonly _loading = signal(false);
  private readonly _error = signal<string | null>(null);

  readonly snapshots = this._snapshots.asReadonly();
  readonly loading = this._loading.asReadonly();
  readonly error = this._error.asReadonly();

  load(): void {
    this._loading.set(true);
    this._error.set(null);
    this.proxy.list()
      .pipe(finalize(() => this._loading.set(false)))
      .subscribe({
        next: (snaps) => this._snapshots.set(snaps ?? []),
        error: () => this._error.set('Не удалось загрузить снапшоты')
      });
  }

  createFromRepo(repo: string, name: string, description: string, onDone: () => void): void {
    this.proxy.createFromRepo(repo, name, description).subscribe({
      next: () => {
        this.toastr.success('Снапшот', `«${name}» создан из «${repo}»`);
        this.load();
        onDone();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось создать снапшот из «${repo}»`)
    });
  }

  remove(name: string): void {
    this.proxy.remove(name).subscribe({
      next: () => {
        this.toastr.success('Снапшот', `«${name}» удалён`);
        this.load();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось удалить «${name}» (опубликован?)`)
    });
  }
}
