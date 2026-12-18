import { Component, computed, input, output } from '@angular/core';
import { NgClass } from '@angular/common';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { IconProp } from '@fortawesome/fontawesome-svg-core';

export type ButtonMode = 'legacy' | 'dropdown';
export type ButtonVariant = 'filled' | 'outline';
export type ButtonSize = 'sm' | 'md';

@Component({
  selector: 'afr-button',
  imports: [
    NgClass,
    FontAwesomeModule,
  ],
  templateUrl: './button.html',
  styleUrl: './button.scss'
})
export class AfrButton {
  // ── Inputs → Signals ──────────────────────────────────────
  readonly bText = input<string>();
  readonly bIcon = input<IconProp>();
  readonly bStyle = input<string>('');
  readonly bColor = input<
    'red' | 'orange' | 'amber' | 'yellow' | 'lime'
    | 'green' | 'emerald' | 'teal' | 'cyan' | 'sky' | 'blue'
    | 'indigo' | 'violet' | 'purple' | 'fuchsia' | 'pink' | 'rose'
    | 'slate' | 'gray' | 'zinc' | 'neutral' | 'stone' | 'taupe'
    | 'mauve' | 'mist' | 'olive'
  >('green');

  /**
   * Режим кнопки (паттерн wMode/dtType библиотеки):
   * - legacy — просто кнопка (нынешнее поведение);
   * - dropdown — кнопка-триггер: базовый контент + каретка caret-down,
   *   поворачивающаяся при открытии панели (см. afr-dropdown).
   */
  readonly bMode = input<ButtonMode>('legacy');

  /** Вариант заливки: filled — градиент; outline — обрамление (бордер + текст). */
  readonly bVariant = input<ButtonVariant>('filled');

  /** Единый размер для обоих режимов: sm = px-2.5 py-1 text-xs; md = px-3 py-1.5 text-sm. */
  readonly bSize = input<ButtonSize>('md');

  readonly wText = input(true);
  readonly wIcon = input(false);
  readonly isDirty = input(false);
  readonly disabled = input(false);

  // ── Output → Signal ───────────────────────────────────────
  readonly bClick = output<Event>();

  // ── Helpers ──────────────────────────────────────────────
  getTrackColorClasses(): string {
    if (this.disabled()) {
      return 'afr-btn-disabled';
    }
    const prefix = this.bVariant() === 'outline' ? 'afr-btn-outline' : 'afr-btn';
    return `${prefix}-${this.bColor()}`;
  }

  getSizeClasses(): string {
    return this.bSize() === 'sm' ? 'afr-btn-sm' : 'afr-btn-md';
  }

  protected readonly isDropdown = computed(() => this.bMode() === 'dropdown');

  /** Нейтральные цвета (secondary): wave-полоса тёмная, белая была бы невидима на светлом фоне. */
  protected readonly isNeutral = computed(() =>
    ['slate', 'gray', 'zinc', 'neutral', 'stone'].includes(this.bColor())
  );

  // ── Handler ──────────────────────────────────────────────
  onBtnClick(evt: Event): void {
    this.bClick.emit(evt);
  }
}
