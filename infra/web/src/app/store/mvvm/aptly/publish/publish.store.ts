import { Injectable, inject, signal } from '@angular/core';
import { finalize } from 'rxjs';

import { ToastrService } from '@afr/components';

import { PublishEndpoint } from './publish.model';
import { PublishProxy } from './publish.proxy';

@Injectable({ providedIn: 'root' })
export class PublishStore {
  private readonly proxy = inject(PublishProxy);
  private readonly toastr = inject(ToastrService);

  private readonly _endpoints = signal<PublishEndpoint[]>([]);
  private readonly _loading = signal(false);
  private readonly _error = signal<string | null>(null);

  readonly endpoints = this._endpoints.asReadonly();
  readonly loading = this._loading.asReadonly();
  readonly error = this._error.asReadonly();

  load(): void {
    this._loading.set(true);
    this._error.set(null);
    this.proxy.list()
      .pipe(finalize(() => this._loading.set(false)))
      .subscribe({
        next: (eps) => this._endpoints.set(eps ?? []),
        error: () => this._error.set('Не удалось загрузить публикации')
      });
  }

  publishSnapshot(snapshot: string, distribution: string, component: string, archs: string[], sign: boolean, onDone: () => void): void {
    this.proxy.publishSnapshot(snapshot, distribution, component, archs, sign).subscribe({
      next: () => {
        this.toastr.success('Опубликовано', `«${snapshot}» → ${distribution}/${component}`);
        this.load();
        onDone();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось опубликовать «${snapshot}»`)
    });
  }

  update(prefix: string, distribution: string): void {
    this.proxy.update(prefix, distribution).subscribe({
      next: () => {
        this.toastr.success('Обновлено', `${prefix}/${distribution}`);
        this.load();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось обновить ${prefix}/${distribution}`)
    });
  }

  switch(prefix: string, distribution: string, snapshot: string, component: string, onDone: () => void): void {
    this.proxy.switch(prefix, distribution, snapshot, component).subscribe({
      next: () => {
        this.toastr.success('Переключено', `${prefix}/${distribution} ← «${snapshot}»`);
        this.load();
        onDone();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось переключить ${prefix}/${distribution}`)
    });
  }

  drop(prefix: string, distribution: string): void {
    this.proxy.drop(prefix, distribution).subscribe({
      next: () => {
        this.toastr.success('Снято', `Публикация ${prefix}/${distribution} удалена`);
        this.load();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось удалить ${prefix}/${distribution}`)
    });
  }
}
