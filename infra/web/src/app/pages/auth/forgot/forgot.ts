import { Component, inject } from '@angular/core';
import { FormsModule, ReactiveFormsModule, FormBuilder, FormGroup, Validators } from '@angular/forms';

import { Router } from '@angular/router';

import { AfrInput, AfrButton } from '@afr/components';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { I18nService } from '@afr/i18n';

import { emailValidator } from '@afr/validators';

@Component({
  selector: 'afr-pages-auth-forgot',
  imports: [
    FontAwesomeModule,

    FormsModule,
    ReactiveFormsModule,

    AfrInput,
    AfrButton,
  ],
  templateUrl: './forgot.html',
  styleUrl: './forgot.scss'
})
export class AfrAuthForgot {
  private fb = inject(FormBuilder);
  private router = inject(Router);
  protected readonly i18n = inject(I18nService);

  forgotForm: FormGroup;

  constructor() {
    this.forgotForm = this.fb.group({
      email: [null, [Validators.required, emailValidator()]]
    });
  }

  doSend(evt: Event) {
    evt.stopPropagation();
    // TODO: wire AppVm when MVVM is connected
  }

  doBack(evt: Event) {
    evt.stopPropagation();
    this.router.navigate(['auth', 'login']);
  }
}
