import {
  Component,
  computed,
  input
} from '@angular/core';

export type BadgeVariant =
  | 'default'
  | 'success'
  | 'danger'
  | 'warning'
  | 'muted'
  | 'sky';

@Component({
  selector: 'afr-badge',
  templateUrl: './badge.html',
  styleUrl: './badge.scss'
})
export class AfrBadge {
  readonly variant = input<BadgeVariant>('default');
  readonly count = input<number | null>(null);

  protected readonly hasCount = computed(() => {
    const value = this.count();
    return value != null && value > 0;
  });

  protected readonly classes = computed(() => {
    const map: { [key in BadgeVariant]: string } = {
      default: 'bg-slate-100 text-slate-600 border-slate-300',
      success: 'bg-green-100 text-green-700 border-green-200',
      danger: 'bg-red-100 text-red-700 border-red-200',
      warning: 'bg-amber-100 text-amber-700 border-amber-200',
      muted: 'bg-slate-100 text-slate-400 border-slate-200',
      sky: 'bg-sky-100 text-sky-700 border-sky-200'
    };
    return map[this.variant()];
  });
}
