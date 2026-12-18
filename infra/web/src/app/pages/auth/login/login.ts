import { Component, computed, inject, signal } from '@angular/core';
import { FormsModule } from '@angular/forms';

import { AuthVm } from '../../../store/mvvm/auth/vm/auth.vm';

@Component({
  selector: 'afr-auth-login',
  imports: [FormsModule],
  templateUrl: './login.html',
  styleUrl: './login.scss'
})
export class AfrAuthLogin {
  protected readonly vm = inject(AuthVm);

  protected username = '';
  protected password = '';
  protected readonly showPwd = signal(false);

  protected readonly errorText = computed(() => {
    switch (this.vm.state().error) {
      case 'invalid':
        return 'Неверный логин или пароль';
      case 'server':
        return 'Сервис недоступен — попробуйте позже';
      default:
        return '';
    }
  });

  protected submit(): void {
    const login = this.username.trim();
    if (!login || !this.password || this.vm.state().loading) {
      return;
    }
    this.vm.login(login, this.password);
  }
}
