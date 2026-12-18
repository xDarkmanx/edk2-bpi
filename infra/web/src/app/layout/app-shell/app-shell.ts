import { Component, OnInit, inject } from '@angular/core';
import { RouterLink, RouterLinkActive, RouterOutlet } from '@angular/router';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { IconProp } from '@fortawesome/fontawesome-svg-core';

import { AfrAvatar, AfrDropdown } from '@afr/components';

import { AuthVm } from '../../store/mvvm/auth/vm/auth.vm';
import { SystemVm } from '../../store/mvvm/aptly/system/system.vm';

@Component({
  selector: 'afr-app-shell',
  imports: [
    RouterOutlet,
    RouterLink,
    RouterLinkActive,
    FontAwesomeModule,
    AfrAvatar,
    AfrDropdown
  ],
  templateUrl: './app-shell.html',
  styleUrl: './app-shell.scss'
})
export class AfrAppShell implements OnInit {
  protected readonly auth = inject(AuthVm);
  protected readonly system = inject(SystemVm);

  readonly nav: readonly { link: string; icon: IconProp; label: string }[] = [
    { link: '/app/repos', icon: ['fas', 'box-archive'], label: 'Репозитории' },
    { link: '/app/snapshots', icon: ['fas', 'layer-group'], label: 'Снапшоты' },
    { link: '/app/publish', icon: ['fas', 'rocket'], label: 'Публикации' },
    { link: '/app/upload', icon: ['fas', 'upload'], label: 'Загрузка' },
    { link: '/app/audit', icon: ['fas', 'clipboard-list'], label: 'Аудит' },
    { link: '/app/storage', icon: ['fas', 'gauge-high'], label: 'Система' },
    { link: '/app/profile', icon: ['fas', 'user'], label: 'Профиль' }
  ];

  protected readonly isAdmin = this.auth.isAdmin;

  readonly navAdmin: readonly { link: string; icon: IconProp; label: string }[] = [
    { link: '/app/users', icon: ['fas', 'users-gear'], label: 'Пользователи' },
    { link: '/app/keys', icon: ['fas', 'key'], label: 'Ключи GPG' }
  ];

  ngOnInit(): void {
    this.system.loadVersion();
    this.auth.loadProfile();
  }
}
