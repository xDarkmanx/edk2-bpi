import { Injectable, inject, signal } from '@angular/core';
import { finalize } from 'rxjs';

import { ToastrService } from '@afr/components';

import { PackageRow } from './packages.model';
import { PackagesProxy } from './packages.proxy';

/**
 * Строки таблицы собираются парсингом ref-строк aptly:
 * «P<arch> <name> <version> <hash>» (для source — Psource …).
 */
function parseRef(ref: string): PackageRow | null {
  const m = /^P(\S+) (\S+) (\S+) (\S+)$/.exec(ref);
  if (!m) {
    return null;
  }
  const [, archRaw, name, version] = m;
  const isSource = archRaw === 'source';
  return {
    ref: ref,
    ptype: isSource ? 'source' : 'binary',
    arch: archRaw,
    name: name,
    version: version
  };
}

@Injectable({ providedIn: 'root' })
export class PackagesStore {
  private readonly proxy = inject(PackagesProxy);
  private readonly toastr = inject(ToastrService);

  private readonly _repo = signal('');
  private readonly _rows = signal<PackageRow[]>([]);
  private readonly _loading = signal(false);
  private readonly _error = signal<string | null>(null);

  readonly repo = this._repo.asReadonly();
  readonly rows = this._rows.asReadonly();
  readonly loading = this._loading.asReadonly();
  readonly error = this._error.asReadonly();

  load(repo: string): void {
    this._repo.set(repo);
    this._loading.set(true);
    this._error.set(null);
    this.proxy.list(repo)
      .pipe(finalize(() => this._loading.set(false)))
      .subscribe({
        next: (refs) => this._rows.set(refs.map(parseRef).filter((r): r is PackageRow => r !== null)),
        error: () => this._error.set('Не удалось загрузить пакеты репозитория')
      });
  }

  remove(repo: string, refs: string[]): void {
    this.proxy.remove(repo, refs).subscribe({
      next: () => {
        this.toastr.success('Пакеты', `Удалено из «${repo}»: ${refs.length}`);
        this.load(repo);
      },
      error: () => this.toastr.error('Ошибка', 'Не удалось удалить пакеты')
    });
  }
}
