import {
  Component,
  computed,
  inject,
  input,
  output
} from '@angular/core';

import { NgClass } from '@angular/common';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { I18nService } from '@afr/i18n';

@Component({
  selector: 'afr-pagination',
  imports: [
    NgClass,
    FontAwesomeModule
  ],
  templateUrl: './pagination.html',
  styleUrl: './pagination.scss'
})
export class AfrPagination {
  protected readonly i18n = inject(I18nService);

  readonly currentPage = input<number>(1);
  readonly pageSize = input<number>(20);
  readonly total = input<number>(0);
  readonly pageSizeOptions = input<number[]>([10, 20, 50]);
  readonly siblings = input<number>(1);
  readonly showTotal = input<boolean>(true);
  readonly showPageSize = input<boolean>(true);

  readonly pageChange = output<number>();
  readonly pageSizeChange = output<number>();

  protected readonly totalPages = computed(() => {
    const t = this.total();
    const size = this.pageSize();
    if (t <= 0 || size <= 0) return 1;
    return Math.max(1, Math.ceil(t / size));
  });

  protected readonly rangeStart = computed(() => {
    if (this.total() === 0) return 0;
    return (this.currentPage() - 1) * this.pageSize() + 1;
  });

  protected readonly rangeEnd = computed(() => {
    return Math.min(this.currentPage() * this.pageSize(), this.total());
  });

  protected readonly pages = computed<(number | '...')[]>(() => {
    const last = this.totalPages();
    const current = this.currentPage();
    const sibs = this.siblings();

    if (last <= 1) return [1];

    const left = Math.max(current - sibs, 2);
    const right = Math.min(current + sibs, last - 1);

    const result: (number | '...')[] = [1];

    if (left > 2) {
      result.push('...');
    }

    for (let i = left; i <= right; i++) {
      result.push(i);
    }

    if (right < last - 1) {
      result.push('...');
    }

    result.push(last);
    return result;
  });

  protected readonly isFirst = computed(() => this.currentPage() <= 1);
  protected readonly isLast = computed(() => this.currentPage() >= this.totalPages());

  goTo(page: number | '...'): void {
    if (page === '...') return;
    const last = this.totalPages();
    const target = Math.min(Math.max(page, 1), last);
    if (target !== this.currentPage()) {
      this.pageChange.emit(target);
    }
  }

  prev(): void {
    if (!this.isFirst()) {
      this.pageChange.emit(this.currentPage() - 1);
    }
  }

  next(): void {
    if (!this.isLast()) {
      this.pageChange.emit(this.currentPage() + 1);
    }
  }

  onPageSizeChange(evt: Event): void {
    const select = evt.target as HTMLSelectElement;
    const value = Number(select.value);
    if (!Number.isNaN(value)) {
      this.pageSizeChange.emit(value);
    }
  }
}
