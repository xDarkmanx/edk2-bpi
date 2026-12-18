import { Injectable, computed, inject, signal } from '@angular/core';

import { UploadStore } from './upload.store';

export interface UploadState {
  dirs: { Name: string; Files: string[] }[];
  queue: { name: string; progress: number; status: string }[];
  loading: boolean;
}

@Injectable({ providedIn: 'root' })
export class UploadVm {
  private readonly store = inject(UploadStore);

  readonly selectedRepo = signal('');

  readonly state = computed<UploadState>(() => ({
    dirs: this.store.dirs(),
    queue: this.store.queue(),
    loading: this.store.loading()
  }));

  load(): void {
    this.store.load();
  }

  uploadFile(file: File): void {
    this.store.uploadFile(file);
  }

  addToRepo(dir: string, file: string): void {
    const repo = this.selectedRepo();
    if (repo) {
      this.store.addToRepo(repo, dir, file);
    }
  }

  removeUploaded(dir: string, file: string): void {
    this.store.removeUploaded(dir, file);
  }
}
