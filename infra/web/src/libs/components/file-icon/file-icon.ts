import { Component, computed, inject, input } from '@angular/core';
import { DomSanitizer, SafeHtml } from '@angular/platform-browser';

import svgsData from './material-icon-svgs.json';
import rulesData from './material-icon-rules.json';

const FILE_ICONS = svgsData as {[key: string]: string};
const FILE_EXT_ICONS = (rulesData as { fileExtensions: {[key: string]: string} }).fileExtensions;
const FILE_NAME_ICONS = (rulesData as { fileNames: {[key: string]: string} }).fileNames;

const NAME_OVERRIDES: {[key: string]: string} = {
  'readme': 'markdown',
  'readme.md': 'markdown',
  'readme.txt': 'markdown',
  'readme.markdown': 'markdown',
};

@Component({
  selector: 'afr-file-icon',
  templateUrl: './file-icon.html',
  styleUrl: './file-icon.scss',
})
export class AfrFileIcon {
  private readonly sanitizer = inject(DomSanitizer);

  readonly name = input.required<string>();
  readonly type = input<'tree' | 'blob'>('blob');

  readonly svg = computed<SafeHtml>(() => {
    const iconName = this.resolveIcon();
    const raw = FILE_ICONS[iconName] ?? FILE_ICONS['file'] ?? '';
    return this.sanitizer.bypassSecurityTrustHtml(raw);
  });

  private resolveIcon(): string {
    if (this.type() === 'tree') {
      return 'folder';
    }

    const lower = this.name().toLowerCase();

    if (NAME_OVERRIDES[lower]) {
      return NAME_OVERRIDES[lower];
    }

    if (FILE_NAME_ICONS[lower]) {
      return FILE_NAME_ICONS[lower];
    }

    const dotIdx = lower.lastIndexOf('.');
    if (dotIdx >= 0) {
      const ext = lower.slice(dotIdx + 1);
      if (FILE_EXT_ICONS[ext]) {
        return FILE_EXT_ICONS[ext];
      }
    }

    return 'file';
  }
}
