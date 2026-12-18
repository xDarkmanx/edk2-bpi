import { inject } from "@angular/core";
import { HttpErrorResponse, HttpInterceptorFn, HttpRequest } from "@angular/common/http";
import { catchError, throwError } from "rxjs";

import { ToastrService } from "@afr/components";
import { I18nService } from "@afr/i18n";

// withCredentials: cookie-сессию aptly-gw (aptly_session) надо слать и через
// dev-server proxy с changeOrigin.
const withCreds = <T>(req: HttpRequest<T>): HttpRequest<T> =>
  req.withCredentials ? req : req.clone({ withCredentials: true });

// auth-эндпоинты сами управляют сессией: их 401 — это «неверный пароль»,
// никаких тостов и переустановок состояния.
const AUTH_ENDPOINTS = ['/auth/login', '/auth/logout'];
const isAuthEndpoint = (url: string): boolean =>
  AUTH_ENDPOINTS.some(p => url.includes(p));

export const ApiInterceptor: HttpInterceptorFn = (req, next) => {
  const tServ = inject(ToastrService);
  const i18n = inject(I18nService);

  return next(withCreds(req)).pipe(
    catchError((error: HttpErrorResponse) => {
      if (error instanceof HttpErrorResponse && !isAuthEndpoint(req.url)) {

        if (error.status === 400) {
          const msg = error.error?.msg || error.error?.message || i18n.t('error.bad_request');
          tServ.warning(i18n.t('error.validation'), msg, 5000);
        }

        // 401 на API — сессия гейтвея умерла; sessionGuard вернёт на логин.
        if (error.status === 401) {
          tServ.warning(i18n.t('error.session_expired'), i18n.t('error.session_expired_desc'), 4000);
        }

        if (error.status === 403) {
          const msg = error.error?.msg || error.error?.message || i18n.t('error.forbidden');
          tServ.error(i18n.t('error.access'), msg, 6000);
        }

        if (error.status === 409) {
          const msg = error.error?.msg || error.error?.message || i18n.t('error.conflict');
          tServ.error(i18n.t('toast.error'), msg, 6000);
        }

        if (error.status >= 500) {
          tServ.error(i18n.t('error.server'), i18n.t('error.server_desc'), 7000);
        }
      }

      return throwError(() => error);
    })
  );
};
