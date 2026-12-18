import {
  Component,
  computed,
  input,
  signal
} from '@angular/core';

export type TooltipPlacement =
  | 'top'
  | 'bottom'
  | 'left'
  | 'right';

@Component({
  selector: 'afr-tooltip',
  templateUrl: './tooltip.html',
  styleUrl: './tooltip.scss'
})
export class AfrTooltip {
  readonly text = input<string>('');
  readonly placement = input<TooltipPlacement>('top');

  protected readonly visible = signal(false);

  protected readonly panelClasses = computed(() => {
    const map: { [key in TooltipPlacement]: string } = {
      top: 'bottom-full left-1/2 -translate-x-1/2 mb-1',
      bottom: 'top-full left-1/2 -translate-x-1/2 mt-1',
      left: 'right-full top-1/2 -translate-y-1/2 mr-1',
      right: 'left-full top-1/2 -translate-y-1/2 ml-1'
    };
    return map[this.placement()];
  });

  show(): void {
    if (this.text()) {
      this.visible.set(true);
    }
  }

  hide(): void {
    this.visible.set(false);
  }
}
