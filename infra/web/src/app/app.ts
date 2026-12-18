import { Component, inject } from '@angular/core';
import { RouterOutlet } from '@angular/router';

import { FaIconLibrary } from '@fortawesome/angular-fontawesome';
import { fas } from '@fortawesome/free-solid-svg-icons';
import { far } from '@fortawesome/free-regular-svg-icons';
import { fab } from '@fortawesome/free-brands-svg-icons';

import { AfrToastr } from '@afr/components';
import { I18nService } from '@afr/i18n';

import { authI18n } from './pages/auth/i18n';

@Component({
  selector: 'afr-root',
  imports: [
    RouterOutlet,
    AfrToastr
  ],
  templateUrl: './app.html',
  styleUrl: './app.scss'
})
export class App {
  constructor() {
    inject(FaIconLibrary).addIconPacks(fas, far, fab);

    // Доменный i18n-чанк auth-страниц (error.* — api.interceptor).
    // Компонентные чанки библиотеки (toastr, dialog) регистрируются в самих
    // компонентах — см. co-location.
    inject(I18nService).registerChunk(authI18n);
  }
}
