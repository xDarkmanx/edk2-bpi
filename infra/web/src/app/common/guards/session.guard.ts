import { inject } from '@angular/core';
import { CanActivateFn, Router } from '@angular/router';
import { map } from 'rxjs';

import { AuthStore } from '../../store/mvvm/auth/store/auth.store';

/**
 * Пуск только с живой сессией гейтвея: уже известный пользователь или
 * восстановление по cookie (GET /api/auth/me). Иначе — на логин.
 */
export const sessionGuard: CanActivateFn = () => {
  const store = inject(AuthStore);
  const router = inject(Router);

  if (store.user()) {
    return true;
  }

  return store.me$().pipe(
    map((ok) => ok ? true : router.parseUrl('/auth/login'))
  );
};
