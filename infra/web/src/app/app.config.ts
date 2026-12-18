import { ApplicationConfig, provideBrowserGlobalErrorListeners } from '@angular/core';
import { provideRouter } from '@angular/router';

import { routes } from './app.routes';

import { provideHttpClient, withInterceptors } from '@angular/common/http';
import { ApiInterceptor } from './common/interceptors/api.interceptor';

import {
  AVATAR_CONFIG,
  AvatarSource,
  AvatarConfig
} from '@afr/components';

import { provideEnvironmentAfrMask } from '@afr/mask';

export const appConfig: ApplicationConfig = {
  providers: [
    provideBrowserGlobalErrorListeners(),
    provideRouter(routes),

    provideHttpClient(
      withInterceptors([
        ApiInterceptor
      ])
    ),

    {
      provide: AVATAR_CONFIG,
      useValue: {
        sourcePriorityOrder: [
          AvatarSource.GRAVATAR,
          AvatarSource.INITIALS
        ],
        disableSrcCache: false
      } as AvatarConfig
    },

    provideEnvironmentAfrMask({
      validation: false
    }),
  ]
};
