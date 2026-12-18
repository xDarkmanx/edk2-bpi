import { Injectable, computed, inject } from '@angular/core';
import { Router } from '@angular/router';

import { AuthError, AuthStore, UserRole } from '../store/auth.store';

export interface AuthState {
  user: string | null;
  role: UserRole;
  email: string;
  loading: boolean;
  error: AuthError;
}

@Injectable({ providedIn: 'root' })
export class AuthVm {
  private readonly store = inject(AuthStore);
  private readonly router = inject(Router);

  readonly state = computed<AuthState>(() => ({
    user: this.store.user(),
    role: this.store.role(),
    email: this.store.email(),
    loading: this.store.loading(),
    error: this.store.error()
  }));

  readonly isAdmin = computed(() => this.store.role() === 'admin');

  readonly tokens = computed(() => this.store.tokens());

  login(login: string, password: string): void {
    this.store.login(login, password).subscribe({
      next: () => void this.router.navigate(['/app/repos']),
      // сама ошибка уже в state().error — компонент её показывает
      error: () => undefined
    });
  }

  logout(): void {
    this.store.logout();
    void this.router.navigate(['/auth/login']);
  }

  loadProfile(): void {
    this.store.loadProfile();
  }

  saveEmail(email: string, onDone: () => void): void {
    this.store.saveEmail(email, onDone);
  }

  changePassword(oldPassword: string, newPassword: string, onDone: () => void): void {
    this.store.changePassword(oldPassword, newPassword, onDone);
  }

  loadTokens(): void {
    this.store.loadTokens();
  }

  createToken(name: string, ttlDays: number | null, onSecret: (secret: string) => void): void {
    this.store.createToken(name, ttlDays).subscribe({
      next: (secret) => {
        this.store.loadTokens();
        onSecret(secret);
      },
      error: () => undefined
    });
  }

  deleteToken(id: number): void {
    this.store.deleteToken(id);
  }
}
