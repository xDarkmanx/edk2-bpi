import { HttpClient, HttpErrorResponse } from '@angular/common/http';
import { Injectable, inject, signal } from '@angular/core';
import { Observable, catchError, finalize, map, of, tap, throwError } from 'rxjs';

import { ToastrService } from '@afr/components';
import { environment } from '@afr/environment';

export type AuthError = 'invalid' | 'server' | null;
export type UserRole = 'admin' | 'viewer';

export interface AuthSession {
  login: string;
  role?: UserRole;
}

export interface PatToken {
  id: number;
  name: string;
  prefix: string;
  expires_at: string | null;
  created_at: string;
}

/**
 * Хранилище сессии aptly-гейтвея (cookie aptly_session ставит бэкенд)
 * + PAT пользователя. Bespoke-стор на signals.
 */
@Injectable({ providedIn: 'root' })
export class AuthStore {
  private readonly http = inject(HttpClient);
  private readonly toastr = inject(ToastrService);

  private readonly _user = signal<string | null>(null);
  private readonly _role = signal<UserRole>('viewer');
  private readonly _email = signal('');
  private readonly _loading = signal(false);
  private readonly _error = signal<AuthError>(null);

  private readonly _tokens = signal<PatToken[]>([]);

  readonly user = this._user.asReadonly();
  readonly role = this._role.asReadonly();
  readonly email = this._email.asReadonly();
  readonly loading = this._loading.asReadonly();
  readonly error = this._error.asReadonly();
  readonly tokens = this._tokens.asReadonly();

  login(login: string, password: string): Observable<AuthSession> {
    this._loading.set(true);
    this._error.set(null);
    return this.http.post<AuthSession>(`${environment.api}/auth/login`, { login: login, password: password }).pipe(
      tap({ next: (s) => {
        this._user.set(s.login);
        this._role.set(s.role ?? 'viewer');
      } }),
      catchError((e: HttpErrorResponse) => {
        this._error.set(e.status === 401 || e.status === 400 ? 'invalid' : 'server');
        return throwError(() => e);
      }),
      finalize(() => this._loading.set(false))
    );
  }

  logout(): void {
    this.http.post(`${environment.api}/auth/logout`, {}).subscribe({
      complete: () => this.reset(),
      error: () => this.reset()
    });
  }

  /** Проверка живой сессии (cookie) — восстановление состояния после F5. */
  me$(): Observable<boolean> {
    return this.http.get<AuthSession>(`${environment.api}/auth/me`).pipe(
      map((s) => {
        this._user.set(s.login);
        this._role.set(s.role ?? 'viewer');
        return true;
      }),
      catchError(() => of(false))
    );
  }

  loadProfile(): void {
    this.http.get<{ login: string; email: string }>(`${environment.api}/auth/profile`)
      .subscribe((p) => {
        this._user.set(p.login);
        this._email.set(p.email ?? '');
      });
  }

  saveEmail(email: string, onDone: () => void): void {
    this.http.put(`${environment.api}/auth/profile`, { email: email }).subscribe({
      next: () => {
        this._email.set(email);
        this.toastr.success('Профиль', 'Email сохранён — аватар Gravatar обновится');
        onDone();
      },
      error: () => this.toastr.error('Ошибка', 'Не удалось сохранить email')
    });
  }

  changePassword(oldPassword: string, newPassword: string, onDone: () => void): void {
    this.http.post(`${environment.api}/auth/password`, { old_password: oldPassword, new_password: newPassword })
      .subscribe({
        next: () => {
          this.toastr.success('Пароль', 'Изменён. Прочие сессии завершены.');
          onDone();
        },
        error: (e: HttpErrorResponse) => {
          const msg = e.status === 401
            ? 'Старый пароль неверен'
            : e.status === 400
              ? 'Новый пароль — минимум 8 символов'
              : 'Сервис недоступен';
          this.toastr.error('Ошибка', msg);
        }
      });
  }

  // ── PAT ───────────────────────────────────────────────────────

  loadTokens(): void {
    this.http.get<PatToken[]>(`${environment.api}/auth/tokens`)
      .subscribe((t) => this._tokens.set(t ?? []));
  }

  createToken(name: string, ttlDays: number | null): Observable<string> {
    return this.http.post<{ token: string }>(`${environment.api}/auth/tokens`, {
      name: name,
      ttl_days: ttlDays ?? 0
    }).pipe(map((r) => r.token));
  }

  deleteToken(id: number): void {
    this.http.delete(`${environment.api}/auth/tokens/${id}`).subscribe({
      next: () => {
        this.toastr.success('Токен', 'Отозван');
        this.loadTokens();
      },
      error: () => this.toastr.error('Ошибка', 'Не удалось удалить токен')
    });
  }

  private reset(): void {
    this._user.set(null);
    this._error.set(null);
  }
}
