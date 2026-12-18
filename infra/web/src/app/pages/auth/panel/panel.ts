import { Component, inject } from '@angular/core';

import { AuthVm } from '../../../store/mvvm/auth/vm/auth.vm';

/**
 * Временная заглушка после входа: подтверждает живую сессию
 * и не пускает в каркас git-приложения. Заменится экраном Repos.
 */
@Component({
  selector: 'afr-panel',
  imports: [],
  templateUrl: './panel.html',
  styleUrl: './panel.scss'
})
export class AfrAuthPanel {
  protected readonly vm = inject(AuthVm);
}
