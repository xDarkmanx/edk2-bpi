import { Component, computed, input, output } from '@angular/core';
import { NgClass } from '@angular/common';
import { RouterLink } from '@angular/router';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { IconProp } from '@fortawesome/fontawesome-svg-core';

/**
 * Стандартный пункт меню для панели `afr-dropdown` (слот afrDdBody).
 * Ссылка (iLink) или кнопка; иконка + текст + опциональный бейдж;
 * состояния active/disabled, вариант danger (красный, для logout/delete).
 */
@Component({
  selector: 'afr-dropdown-item',
  imports: [NgClass, RouterLink, FontAwesomeModule],
  templateUrl: './dropdown-item.html',
  host: { style: 'display: block' },
})
export class AfrDropdownItem {
  /** Ссылка (routerLink). Не задан — рендерится кнопка с output iClick. */
  readonly iLink = input<string | unknown[]>();

  readonly iIcon = input<IconProp>();
  readonly iText = input<string>('');
  readonly iBadge = input<string | number>('');
  readonly active = input<boolean>(false);
  readonly disabled = input<boolean>(false);
  readonly danger = input<boolean>(false);

  readonly iClick = output<Event>();

  protected readonly itemClasses = computed(() => {
    if (this.disabled()) {
      return 'flex w-full cursor-not-allowed items-center gap-2 px-3 py-2 text-left text-sm text-slate-300';
    }
    if (this.danger()) {
      return 'flex w-full items-center gap-2 px-3 py-2 text-left text-sm text-red-600 hover:bg-red-50';
    }
    if (this.active()) {
      return 'flex w-full items-center gap-2 px-3 py-2 text-left text-sm bg-sky-50 text-sky-700';
    }
    return 'flex w-full items-center gap-2 px-3 py-2 text-left text-sm text-slate-700 hover:bg-slate-50';
  });

  protected onItemClick(evt: Event): void {
    if (this.disabled()) return;
    this.iClick.emit(evt);
  }
}
