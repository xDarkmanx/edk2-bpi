import { Component, OnInit, computed, inject, signal } from '@angular/core';
import { FormControl, NonNullableFormBuilder, ReactiveFormsModule, Validators } from '@angular/forms';
import { Router } from '@angular/router';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { AfrButton, AfrDialog, AfrInput, AfrPanel, DialogService } from '@afr/components';

import { UserRecord, UsersStore } from '../../../store/mvvm/aptly/users/users.store';
import { AuthStore } from '../../../store/mvvm/auth/store/auth.store';

@Component({
  selector: 'afr-users',
  imports: [
    ReactiveFormsModule,
    FontAwesomeModule,
    AfrPanel,
    AfrButton,
    AfrInput,
    AfrDialog
  ],
  templateUrl: './users.html',
  styleUrl: './users.scss'
})
export class AfrUsers implements OnInit {
  protected readonly store = inject(UsersStore);
  protected readonly me = inject(AuthStore).user;
  private readonly router = inject(Router);
  protected readonly dialog = inject(DialogService);
  private readonly fb = inject(NonNullableFormBuilder);

  protected readonly search = signal('');
  protected readonly pendingDelete = signal<UserRecord | null>(null);
  protected readonly pending = signal<UserRecord | null>(null);

  protected readonly resetControl = new FormControl('', [Validators.required, Validators.minLength(8)]);

  protected readonly form = this.fb.group({
    login: ['', [Validators.required, Validators.minLength(2)]],
    password: ['', [Validators.required, Validators.minLength(8)]],
    email: [''],
    role: ['viewer' as 'admin' | 'viewer']
  });

  readonly vm = computed(() => {
    const q = this.search().trim().toLowerCase();
    const items = this.store.users();
    return !q
      ? items
      : items.filter((u) =>
          u.login.toLowerCase().includes(q) ||
          (u.email ?? '').toLowerCase().includes(q));
  });

  ngOnInit(): void {
    this.store.load();
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected openCreate(): void {
    this.form.reset({ login: '', password: '', email: '', role: 'viewer' });
    this.dialog.open('aptly-user-form');
  }

  protected submitCreate(): void {
    if (this.form.invalid) {
      this.form.markAllAsTouched();
      return;
    }
    const { login, password, email, role } = this.form.getRawValue();
    this.store.create(login.trim(), password, email.trim(), role, () =>
      this.dialog.close('aptly-user-form')
    );
  }

  protected toggleRole(u: UserRecord): void {
    this.store.setRole(u.login, u.role === 'admin' ? 'viewer' : 'admin');
  }

  /** Клик по карточке: свой профиль — в /app/profile, чужой — в его карточку. */
  protected openUser(u: UserRecord): void {
    void this.router.navigate([u.login === this.me() ? '/app/profile' : `/app/users/${u.login}`]);
  }

  protected openReset(u: UserRecord): void {
    this.pending.set(u);
    this.resetControl.reset('');
    this.dialog.open('aptly-user-reset');
  }

  protected submitReset(): void {
    const u = this.pending();
    if (!u || this.resetControl.invalid) {
      this.resetControl.markAsTouched();
      return;
    }
    const pass = this.resetControl.value ?? '';
    this.dialog.close('aptly-user-reset');
    this.pending.set(null);
    this.store.resetPassword(u.login, pass, () => undefined);
  }

  protected askDelete(u: UserRecord): void {
    this.pendingDelete.set(u);
    this.dialog.open('aptly-user-delete');
  }

  protected confirmDelete(): void {
    const u = this.pendingDelete();
    this.dialog.close('aptly-user-delete');
    this.pendingDelete.set(null);
    if (u) {
      this.store.remove(u.login);
    }
  }
}
