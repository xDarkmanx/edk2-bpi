// toastr.ts
import {
  Component,
  inject
} from '@angular/core';

import { NgClass } from '@angular/common';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { I18nService } from '@afr/i18n';

import { ToastrItem } from './models/toastr.model';
import { ToastrService } from './services/toastr.service';
import { toastrI18n } from './i18n';

@Component({
  selector: 'afr-toastr',
  imports: [
    NgClass,
    FontAwesomeModule,
  ],
  templateUrl: './toastr.html',
  styleUrl: './toastr.scss'
})
export class AfrToastr {
  private toastrService = inject(ToastrService);

  constructor() {
    // co-location: чанк переводов компонента едет с ним (идемпотентно).
    inject(I18nService).registerChunk(toastrI18n);
  }

  get notifyData(): ToastrItem[] {
    return this.toastrService.items();
  }

  closeNotify(id: string): void {
    this.toastrService.dismiss(id);
  }
}
