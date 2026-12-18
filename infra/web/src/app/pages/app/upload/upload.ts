import { Component, OnInit, inject, signal } from '@angular/core';

import { AfrButton, AfrPanel } from '@afr/components';

import { ReposVm } from '../../../store/mvvm/aptly/repos/repos.vm';
import { UploadVm } from '../../../store/mvvm/aptly/upload/upload.vm';

@Component({
  selector: 'afr-upload',
  imports: [AfrPanel, AfrButton],
  templateUrl: './upload.html',
  styleUrl: './upload.scss'
})
export class AfrUpload implements OnInit {
  protected readonly vm = inject(UploadVm);
  protected readonly reposVm = inject(ReposVm);

  protected readonly dragActive = signal(false);
  protected readonly totalFiles = signal(0);

  ngOnInit(): void {
    this.vm.load();
    this.reposVm.load();
  }

  protected onDragOver(evt: DragEvent): void {
    evt.preventDefault();
    this.dragActive.set(true);
  }

  protected onDragLeave(evt: DragEvent): void {
    evt.preventDefault();
    this.dragActive.set(false);
  }

  protected onDrop(evt: DragEvent): void {
    evt.preventDefault();
    this.dragActive.set(false);
    this.pushFiles(evt.dataTransfer?.files);
  }

  protected onFileInput(evt: Event): void {
    this.pushFiles((evt.target as HTMLInputElement).files);
    (evt.target as HTMLInputElement).value = '';
  }

  private pushFiles(list: FileList | null | undefined): void {
    if (!list) {
      return;
    }
    const files = Array.from(list).filter((f) => /\.(deb|dsc|udeb|changes|tar\..+)$/.test(f.name));
    this.totalFiles.set(files.length);
    for (const f of files) {
      this.vm.uploadFile(f);
    }
  }

  protected onRepoChange(evt: Event): void {
    this.vm.selectedRepo.set((evt.target as HTMLSelectElement).value);
  }
}
