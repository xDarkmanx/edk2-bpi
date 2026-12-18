import { HttpClient } from '@angular/common/http';
import { Injectable, inject, signal } from '@angular/core';
import { finalize } from 'rxjs';

import { ToastrService } from '@afr/components';
import { environment } from '@afr/environment';

export interface UserRecord {
  id: number;
  login: string;
  email: string;
  role: 'admin' | 'viewer';
  created_at: string;
}

@Injectable({ providedIn: 'root' })
export class UsersStore {
  private readonly http = inject(HttpClient);
  private readonly toastr = inject(ToastrService);

  private readonly _users = signal<UserRecord[]>([]);
  private readonly _loading = signal(false);
  private readonly _error = signal<string | null>(null);

  readonly users = this._users.asReadonly();
  readonly loading = this._loading.asReadonly();
  readonly error = this._error.asReadonly();

  private readonly base = `${environment.api}/auth/users`;

  load(): void {
    this._loading.set(true);
    this._error.set(null);
    this.http.get<UserRecord[]>(this.base)
      .pipe(finalize(() => this._loading.set(false)))
      .subscribe({
        next: (users) => this._users.set(users ?? []),
        error: () => this._error.set('Не удалось загрузить пользователей')
      });
  }

  create(login: string, password: string, email: string, role: 'admin' | 'viewer', onDone: () => void): void {
    this.http.post(this.base, { login: login, password: password, email: email, role: role }).subscribe({
      next: () => {
        this.toastr.success('Пользователи', `«${login}» создан (${role})`);
        this.load();
        onDone();
      },
      error: () => this.toastr.error('Ошибка', 'Не удалось создать (логин занят? пароль < 8?)')
    });
  }

  setRole(login: string, role: 'admin' | 'viewer'): void {
    this.http.put(`${this.base}/${encodeURIComponent(login)}`, { role: role }).subscribe({
      next: () => {
        this.toastr.success('Пользователи', `«${login}» → ${role}`);
        this.load();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось сменить роль «${login}»`)
    });
  }

  saveEmail(login: string, email: string, onDone: () => void): void {
    this.http.put(`${this.base}/${encodeURIComponent(login)}`, { email: email }).subscribe({
      next: () => {
        this.toastr.success('Пользователи', `Email «${login}» обновлён`);
        this.load();
        onDone();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось обновить email «${login}»`)
    });
  }

  resetPassword(login: string, password: string, onDone: () => void): void {
    this.http.post(`${this.base}/${encodeURIComponent(login)}/password`, { password: password }).subscribe({
      next: () => {
        this.toastr.success('Пароль', `Сброшен для «${login}»; его сессии завершены`);
        onDone();
      },
      error: () => this.toastr.error('Ошибка', 'Пароль — минимум 8 символов')
    });
  }

  remove(login: string): void {
    this.http.delete(`${this.base}/${encodeURIComponent(login)}`).subscribe({
      next: () => {
        this.toastr.success('Пользователи', `«${login}» удалён`);
        this.load();
      },
      error: () => this.toastr.error('Ошибка', `Не удалось удалить «${login}»`)
    });
  }
}
