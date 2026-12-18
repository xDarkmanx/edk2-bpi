import { Route } from '@angular/router';

export const authRoutes: Route[] = [{
  path: '',
  redirectTo: 'login',
  pathMatch: 'full'
}, {
  path: 'login',
  loadComponent: () => import('./auth/login/login').then(c => c.AfrAuthLogin)
}, {
  path: 'panel',
  loadComponent: () => import('./auth/panel/panel').then(c => c.AfrAuthPanel)
}, {
  path: 'forgot',
  loadComponent: () => import('./auth/forgot/forgot').then(c => c.AfrAuthForgot)
}];
