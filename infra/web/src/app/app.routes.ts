import { Routes } from '@angular/router';

import { AfrLayoutAuth } from './layout/common/auth/auth';
import { sessionGuard } from './common/guards/session.guard';

export const routes: Routes = [{
  path: 'auth',
  component: AfrLayoutAuth,
  loadChildren: () => import('./pages/auth.routes').then(r => r.authRoutes)
}, {
  path: 'app',
  canActivate: [sessionGuard],
  loadComponent: () => import('./layout/app-shell/app-shell').then(c => c.AfrAppShell),
  children: [{
    path: '',
    pathMatch: 'full',
    redirectTo: 'repos'
  }, {
    path: 'repos',
    loadComponent: () => import('./pages/app/repos/repos').then(c => c.AfrRepos)
  }, {
    path: 'repos/:name',
    loadComponent: () => import('./pages/app/repo-packages/repo-packages').then(c => c.AfrRepoPackages)
  }, {
    path: 'snapshots',
    loadComponent: () => import('./pages/app/snapshots/snapshots').then(c => c.AfrSnapshots)
  }, {
    path: 'publish',
    loadComponent: () => import('./pages/app/publish/publish').then(c => c.AfrPublish)
  }, {
    path: 'upload',
    loadComponent: () => import('./pages/app/upload/upload').then(c => c.AfrUpload)
  }, {
    path: 'audit',
    loadComponent: () => import('./pages/app/audit/audit').then(c => c.AfrAudit)
  }, {
    path: 'storage',
    loadComponent: () => import('./pages/app/storage/storage').then(c => c.AfrStorage)
  }, {
    path: 'users',
    loadComponent: () => import('./pages/app/users/users').then(c => c.AfrUsers)
  }, {
    path: 'users/:login',
    loadComponent: () => import('./pages/app/user-detail/user-detail').then(c => c.AfrUserDetail)
  }, {
    path: 'keys',
    loadComponent: () => import('./pages/app/keys/keys').then(c => c.AfrKeys)
  }, {
    path: 'profile',
    loadComponent: () => import('./pages/app/profile/profile').then(c => c.AfrProfile)
  }]
}, {
  path: '',
  pathMatch: 'full',
  redirectTo: 'app'
}, {
  path: '**',
  redirectTo: 'app'
}];
