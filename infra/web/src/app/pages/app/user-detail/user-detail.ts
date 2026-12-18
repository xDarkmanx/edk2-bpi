import { DatePipe } from '@angular/common';
import { Component, OnInit, computed, effect, inject, signal, untracked } from '@angular/core';
import { FormControl, ReactiveFormsModule, Validators } from '@angular/forms';
import { ActivatedRoute, Router, RouterLink } from '@angular/router';

import { AfrAvatar, AfrButton, AfrDialog, AfrInput, AfrPanel, DialogService } from '@afr/components';

import { UsersStore } from '../../../store/mvvm/aptly/users/users.store';

@Component({
  selector: 'afr-user-detail',
  imports: [
    DatePipe,
    ReactiveFormsModule,
    RouterLink,
    AfrPanel,
    AfrButton,
    AfrInput,
    AfrDialog,
    AfrAvatar
  ],
  templateUrl: './user-detail.html',
  styleUrl: './user-detail.scss'
})
export class AfrUserDetail implements OnInit {
  protected readonly store = inject(UsersStore);
  protected readonly dialog = inject(DialogService);
  private readonly route = inject(ActivatedRoute);
  private readonly router = inject(Router);

  protected readonly login = this.route.snapshot.paramMap.get('login') ?? '';
  protected readonly pendingDelete = signal(false);

  protected readonly emailControl = new FormControl('', [Validators.maxLength(254)]);
  protected readonly resetControl = new FormControl('', [Validators.required, Validators.minLength(8)]);

  readonly user = computed(() =>
    this.store.users().find((u) => u.login === this.login) ?? null);

  constructor() {
    // Когда список приедет с бэкенда — подставляем email в форму.
    effect(() => {
      const u = this.user();
      if (u) {
        untracked(() => this.emailControl.setValue(u.email));
      }
    });
  }

  ngOnInit(): void {
    if (this.store.users().length === 0) {
      this.store.load();
    }
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected saveEmail(): void {
    if (this.emailControl.invalid) {
      this.emailControl.markAsTouched();
      return;
    }
    this.store.saveEmail(this.login, this.emailControl.value?.trim() ?? '', () => undefined);
  }

  protected toggleRole(): void {
    const u = this.user();
    if (u) {
      this.store.setRole(u.login, u.role === 'admin' ? 'viewer' : 'admin');
    }
  }

  protected openReset(): void {
    this.resetControl.reset('');
    this.dialog.open('user-reset');
  }

  protected submitReset(): void {
    if (this.resetControl.invalid) {
      this.resetControl.markAllAsTouched();
      return;
    }
    const pass = this.resetControl.value ?? '';
    this.dialog.close('user-reset');
    this.store.resetPassword(this.login, pass, () => undefined);
  }

  protected askDelete(): void {
    this.pendingDelete.set(true);
    this.dialog.open('user-delete');
  }

  protected confirmDelete(): void {
    this.dialog.close('user-delete');
    this.pendingDelete.set(false);
    this.store.remove(this.login);
    void this.router.navigate(['/app/users']);
  }
}
