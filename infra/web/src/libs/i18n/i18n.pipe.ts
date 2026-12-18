import { Pipe, PipeTransform, inject } from '@angular/core';

import { I18nService } from './i18n.service';

@Pipe({ name: 'i18n', pure: false })
export class AfrI18nPipe implements PipeTransform {
  private service = inject(I18nService);

  transform(key: string, params?: {[key: string]: string | number}): string {
    return this.service.t(key, params);
  }
}
