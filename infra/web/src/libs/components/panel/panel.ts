import { Component, Directive, contentChild, input } from '@angular/core';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { IconProp } from '@fortawesome/fontawesome-svg-core';

/** Маркер кастомного содержимого шапки панели (`afrPHeaderBody`). */
@Directive({ selector: '[afrPHeaderBody]' })
export class PanelHeaderBody {}

/**
 * Единая панель всего приложения (дизайн code-tree, см. pages/repo/code):
 * белая карточка `rounded-md border-slate-400` + шапка-полоска `bg-slate-200`.
 *
 * Шапка: либо кастомный контент (`afrPHeaderBody` — напр. latest-commit строчка
 * в браузинге кода), либо дефолт (иконка + pLabel + спиннер). Действия —
 * всегда справа через `afrPHeaderAction`. Тело (`afrPBody`) — без паддинга:
 * full-bleed для таблиц, `px-4 py-3` для текста решает потребитель.
 * Тулбары — узкие белые полоски сверху/снизу.
 */
@Component({
  selector: 'afr-panel',
  imports: [FontAwesomeModule],
  templateUrl: './panel.html',
  styleUrl: './panel.scss',
})
export class AfrPanel {
  /** Текст шапки (дефолтный вид). */
  readonly pLabel = input('');
  /** Иконка слева от лейбла (дефолтный вид шапки). */
  readonly pIcon = input<IconProp | null>(null);
  /** Показывать шапку целиком (default true). */
  readonly wHeader = input(true);
  /** Спиннер обработки в шапке. */
  readonly isProcess = input(false);

  // Toolbars
  readonly wToolbarTop = input(false);
  readonly wToolbarBottom = input(false);

  /** Кастомная шапка спроецирована — дефолтная (label/icon) не рисуется. */
  readonly headerBody = contentChild(PanelHeaderBody);
}
