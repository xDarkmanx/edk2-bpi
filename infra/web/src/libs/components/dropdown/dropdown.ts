import {
  Component,
  ElementRef,
  HostListener,
  computed,
  inject,
  input,
  output,
  signal
} from '@angular/core';

import { NgClass } from '@angular/common';

export type DropdownPlacement =
  | 'bottom-start'
  | 'bottom-end'
  | 'top-start'
  | 'top-end';

@Component({
  selector: 'afr-dropdown',
  imports: [NgClass],
  templateUrl: './dropdown.html',
  styleUrl: './dropdown.scss',
  host: {
    '[class.afr-dd-open]': 'open()',
  },
})
export class AfrDropdown {
  private hostRef = inject(ElementRef<HTMLElement>);

  readonly placement = input<DropdownPlacement>('bottom-start');
  readonly closeOnClick = input<boolean>(true);
  readonly panelClass = input<string>('');

  /**
   * Ширина панели: строка-класс (`'w-56'`) или число → px (`384`).
   * Пусто — авто (по контенту, не меньше min-w-[10rem]).
   */
  readonly panelWidth = input<string | number>('');

  /** Максимальная высота панели: строка-класс (`'max-h-72'`) или число → px. */
  readonly panelMaxHeight = input<string | number>('');

  /** bare — панель без дефолтного py-1 (rich-контент: табы, формы). */
  readonly bare = input<boolean>(false);

  readonly openChange = output<boolean>();

  protected readonly open = signal(false);

  private previouslyFocused: HTMLElement | null = null;

  protected readonly panelClasses = computed(() => {
    const position: { [key in DropdownPlacement]: string } = {
      'bottom-start': 'left-0 top-full mt-1',
      'bottom-end': 'right-0 top-full mt-1',
      'top-start': 'left-0 bottom-full mb-1',
      'top-end': 'right-0 bottom-full mb-1'
    };
    const sizeClasses: string[] = [];
    for (const dim of [this.panelWidth(), this.panelMaxHeight()]) {
      if (typeof dim === 'string' && dim) sizeClasses.push(dim);
    }
    return [
      'absolute z-50 min-w-[10rem] bg-white border border-slate-200 rounded-md shadow-lg',
      this.bare() ? '' : 'py-1',
      position[this.placement()],
      ...sizeClasses,
      this.panelClass()
    ].filter(Boolean).join(' ');
  });

  protected readonly panelWidthPx = computed(() => {
    const w = this.panelWidth();
    return typeof w === 'number' ? `${w}px` : null;
  });

  protected readonly panelMaxHeightPx = computed(() => {
    const h = this.panelMaxHeight();
    return typeof h === 'number' ? `${h}px` : null;
  });

  toggle(evt?: Event): void {
    evt?.stopPropagation();
    this.setOpen(!this.open());
  }

  show(): void {
    this.setOpen(true);
  }

  hide(): void {
    this.setOpen(false);
  }

  protected onTriggerClick(): void {
    this.setOpen(!this.open());
  }

  protected onPanelClick(): void {
    if (this.closeOnClick()) {
      this.setOpen(false);
    }
  }

  /** Клавиатура панели: ArrowUp/Down, Home/End по [role="menuitem"]. */
  protected onPanelKeydown(evt: KeyboardEvent): void {
    if (!this.open()) return;
    let next: number;
    switch (evt.key) {
      case 'ArrowDown':
      case 'ArrowUp':
      case 'Home':
      case 'End':
        break;
      default:
        return;
    }
    evt.preventDefault();
    const host = this.hostRef.nativeElement as HTMLElement;
    const items = Array.from(
      host.querySelectorAll<HTMLElement>('[role="menuitem"]:not([disabled])')
    );
    if (!items.length) return;
    const cur = items.findIndex(el => el === document.activeElement);
    switch (evt.key) {
      case 'ArrowDown':
        next = cur === -1 || cur === items.length - 1 ? 0 : cur + 1;
        break;
      case 'ArrowUp':
        next = cur <= 0 ? items.length - 1 : cur - 1;
        break;
      case 'Home':
        next = 0;
        break;
      default:
        next = items.length - 1;
        break;
    }
    items[next].focus();
  }

  @HostListener('document:click', ['$event'])
  protected onDocumentClick(evt: MouseEvent): void {
    if (!this.open()) return;

    const host = this.hostRef.nativeElement;
    if (!host.contains(evt.target as Node)) {
      this.setOpen(false);
    }
  }

  @HostListener('document:keydown', ['$event'])
  protected onDocumentKeydown(evt: KeyboardEvent): void {
    if (this.open() && evt.key === 'Escape') {
      this.setOpen(false);
    }
  }

  private setOpen(value: boolean): void {
    if (this.open() !== value) {
      if (value) {
        this.previouslyFocused = document.activeElement as HTMLElement | null;
      }
      this.open.set(value);
      this.openChange.emit(value);
      if (!value) {
        this.previouslyFocused?.focus();
        this.previouslyFocused = null;
      }
    }
  }
}
