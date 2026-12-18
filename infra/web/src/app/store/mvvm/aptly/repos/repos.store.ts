import { Injectable, inject, signal } from '@angular/core';
import { finalize } from 'rxjs';

import { ToastrService } from '@afr/components';

import { AptlyRepo, AptlyRepoCreate } from './repos.model';
import { ReposProxy } from './repos.proxy';

@Injectable({ providedIn: 'root' })
export class ReposStore {
  private readonly proxy = inject(ReposProxy);
  private readonly toastr = inject(ToastrService);

  private readonly _repos = signal<AptlyRepo[]>([]);
  private readonly _loading = signal(false);
  private readonly _error = signal<string | null>(null);

  readonly repos = this._repos.asReadonly();
  readonly loading = this._loading.asReadonly();
  readonly error = this._error.asReadonly();

  load(): void {
    this._loading.set(true);
    this._error.set(null);
    this.proxy.list()
      .pipe(finalize(() => this._loading.set(false)))
      .subscribe({
        next: (repos) => this._repos.set(repos),
        error: () => this._error.set('Не удалось загрузить список репозиториев')
      });
  }

  create(repo: AptlyRepoCreate, onDone: () => void): void {
    this.proxy.create(repo).subscribe({
      next: () => {
        this.toastr.success('Репозиторий', `«${repo.Name}» создан`);
        this.load();
        onDone();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось создать «${repo.Name}»`)
    });
  }

  remove(name: string): void {
    this.proxy.remove(name).subscribe({
      next: () => {
        this.toastr.success('Репозиторий', `«${name}» удалён`);
        this.load();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось удалить «${name}»`)
    });
  }
}
