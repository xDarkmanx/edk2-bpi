import { HttpEventType } from '@angular/common/http';
import { Injectable, inject, signal } from '@angular/core';
import { forkJoin, map, switchMap, finalize } from 'rxjs';

import { ToastrService } from '@afr/components';

import { UploadDir, UploadProxy } from './upload.proxy';

export interface QueueItem {
  name: string;
  progress: number;
  status: 'uploading' | 'done' | 'error';
}

@Injectable({ providedIn: 'root' })
export class UploadStore {
  private readonly proxy = inject(UploadProxy);
  private readonly toastr = inject(ToastrService);

  private readonly _dirs = signal<UploadDir[]>([]);
  private readonly _queue = signal<QueueItem[]>([]);
  private readonly _loading = signal(false);

  readonly dirs = this._dirs.asReadonly();
  readonly queue = this._queue.asReadonly();
  readonly loading = this._loading.asReadonly();

  load(): void {
    this._loading.set(true);
    // GET /files → список каталогов, затем файлы каждого (parallel forkJoin).
    this.proxy.dirs()
      .pipe(
        switchMap((dirs) =>
          forkJoin(
            dirs.map((d) =>
              this.proxy.listDir(d).pipe(map((files) => ({ Name: d, Files: files })))
            )
          )
        ),
        finalize(() => this._loading.set(false))
      )
      .subscribe((dirs) => this._dirs.set(dirs));
  }

  uploadFile(file: File): void {
    const item: QueueItem = { name: file.name, progress: 0, status: 'uploading' };
    this._queue.update((q) => [...q, item]);

    this.proxy.upload(file).subscribe({
      next: (evt) => {
        if (evt.type === HttpEventType.UploadProgress && evt.total) {
          const pct = Math.round((evt.loaded / evt.total) * 100);
          this._queue.update((q) => q.map((i) =>
            i === item ? { ...i, progress: pct } : i
          ));
        }
        if (evt.type === HttpEventType.Response) {
          this._queue.update((q) => q.map((i) => i === item ? { ...i, progress: 100, status: 'done' } : i));
          this.load();
        }
      },
      error: () => {
        this._queue.update((q) => q.map((i) => i === item ? { ...i, status: 'error' } : i));
        this.toastr.error('Загрузка', `Ошибка загрузки «${file.name}»`);
      }
    });
  }

  /** Добавляет файл в репозиторий и прибирает за собой upload-каталог. */
  addToRepo(repo: string, dir: string, file: string): void {
    this.proxy.addFile(repo, dir, file).subscribe({
      next: (res) => {
        if (res.FailedFiles && res.FailedFiles.length > 0) {
          const warn = res.Report?.Warnings?.[0] ?? 'aptly не смог обработать файл';
          this.toastr.error('Ошибка', `«${file}»: ${warn}`, 8000);
          return;
        }
        const n = res.Report?.Added?.length ?? 1;
        this.toastr.success('Добавлено', `«${file}» → «${repo}» (${n} пак.)`);
        this.proxy.removeFile(dir, file).subscribe(() => this.load());
      },
      error: () => this.toastr.error('Ошибка', `Не удалось добавить «${file}» в «${repo}»`)
    });
  }

  removeUploaded(dir: string, file: string): void {
    this.proxy.removeFile(dir, file).subscribe({
      next: () => this.load(),
      error: () => this.toastr.error('Ошибка', `Не удалось удалить «${file}»`)
    });
  }
}
