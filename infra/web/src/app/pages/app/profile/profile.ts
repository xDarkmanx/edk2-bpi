import { Component, OnInit, effect, inject, signal, untracked } from '@angular/core';
import { DatePipe } from '@angular/common';
import { NonNullableFormBuilder, ReactiveFormsModule, Validators } from '@angular/forms';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { AfrAvatar, AfrButton, AfrDialog, AfrInput, AfrPanel, DialogService } from '@afr/components';

import { AuthVm } from '../../../store/mvvm/auth/vm/auth.vm';

@Component({
  selector: 'afr-profile',
  imports: [
    DatePipe,
    ReactiveFormsModule,
    FontAwesomeModule,
    AfrPanel,
    AfrButton,
    AfrInput,
    AfrDialog,
    AfrAvatar
  ],
  templateUrl: './profile.html',
  styleUrl: './profile.scss'
})
export class AfrProfile implements OnInit {
  protected readonly vm = inject(AuthVm);
  protected readonly dialog = inject(DialogService);
  private readonly fb = inject(NonNullableFormBuilder);

  /** Секрет нового PAT — показывается один раз. */
  protected readonly freshToken = signal('');
  protected readonly copied = signal(false);

  protected readonly emailForm = this.fb.group({
    email: ['', []]
  });

  protected readonly passwordForm = this.fb.group({
    old: ['', [Validators.required]],
    new: ['', [Validators.required, Validators.minLength(8)]],
    repeat: ['', [Validators.required, Validators.minLength(8)]]
  });

  protected readonly tokenForm = this.fb.group({
    name: ['', [Validators.required, Validators.maxLength(64)]],
    ttl: [0]
  });

  constructor() {
    // Когда профиль приедет с бэкенда — подставляем email в форму.
    effect(() => {
      const email = this.vm.state().email;
      untracked(() => this.emailForm.reset({ email: email }));
    });
  }

  ngOnInit(): void {
    this.vm.loadProfile();
    this.vm.loadTokens();
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected saveEmail(): void {
    if (this.emailForm.invalid) {
      this.emailForm.markAllAsTouched();
      return;
    }
    this.vm.saveEmail(this.emailForm.getRawValue().email.trim(), () => undefined);
  }

  protected submitPassword(): void {
    const { old, new: np, repeat } = this.passwordForm.getRawValue();
    if (this.passwordForm.invalid) {
      this.passwordForm.markAllAsTouched();
      return;
    }
    if (np !== repeat) {
      this.passwordForm.controls.repeat.setErrors({ matching: true });
      return;
    }
    this.vm.changePassword(old, np, () => this.passwordForm.reset({ old: '', new: '', repeat: '' }));
  }

  protected openTokenCreate(): void {
    this.tokenForm.reset({ name: '', ttl: 0 });
    this.dialog.open('aptly-token-form');
  }

  protected submitTokenCreate(): void {
    if (this.tokenForm.invalid) {
      this.tokenForm.markAllAsTouched();
      return;
    }
    const { name, ttl } = this.tokenForm.getRawValue();
    this.dialog.close('aptly-token-form');
    this.vm.createToken(name.trim(), ttl > 0 ? ttl : null, (secret) => {
      this.freshToken.set(secret);
      this.copied.set(false);
      this.dialog.open('aptly-token-secret');
    });
  }

  protected copyFreshToken(): void {
    void navigator.clipboard.writeText(this.freshToken()).then(() => this.copied.set(true));
  }

  protected closeSecret(): void {
    this.dialog.close('aptly-token-secret');
    this.freshToken.set('');
  }
}
