// datatable.ts
import {
  Component,
  input,
  output,
  computed,
  signal,
  inject,
  ContentChildren,
  QueryList,
  AfterContentInit
} from '@angular/core';

import { FormsModule } from '@angular/forms';
import { AfrSelect } from '@afr/components';

import { NgTemplateOutlet, NgClass } from '@angular/common';

import {
  CdkDragDrop,
  CdkDrag,
  CdkDropList,
  moveItemInArray
} from '@angular/cdk/drag-drop';

import { I18nService } from '@afr/i18n';

import { DtColDirective } from './directives/datatable-directive';
import { DataRow, pData, SortConfig } from './models/datatable.model';

import { AfrDataTableLegacy } from './legacy/legacy';
import { AfrDataTableGroup } from './group/group';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

@Component({
  selector: 'afr-datatable',
  imports: [
    NgTemplateOutlet,
    CdkDrag,
    CdkDropList,
    FontAwesomeModule,
    AfrDataTableLegacy,
    AfrDataTableGroup,
    FormsModule,
    AfrSelect,
    NgClass
  ],
  templateUrl: './datatable.html',
  styleUrl: './datatable.scss'
})
export class AfrDataTable<T extends { [key: string]: unknown } = { [key: string]: unknown }> implements AfterContentInit {
  protected readonly i18n = inject(I18nService);

  // ── Inputs (Убрали поиск! Убрали режимы пагинации!) ──────
  readonly dtType = input<'legacy' | 'group' | 'tree'>('legacy');
  readonly data = input.required<readonly DataRow<T>[]>();
  readonly gTag = input<string>('');

  // Pagination UI
  readonly dtPagination = input(false);
  readonly dtPageSize = input(25);
  readonly dtTotal = input(0); // Приходит из Store

  // Selection (true = клик-выбор и подсветка включены; false = ридонли)
  readonly doSelect = input(true);

  // ── Outputs ───────────────────────────────────────────────
  readonly selChange = output<DataRow<T> | undefined>();
  readonly columnsReordered = output<{
    previousIndex: number;
    currentIndex: number;
    columns: DtColDirective<T>[];
  }>();
  readonly sortChange = output<SortConfig[]>();
  readonly pageSizeChange = output<number>();
  readonly pageChange = output<number>();

  // ── Content Children ──────────────────────────────────────
  @ContentChildren(DtColDirective) cols!: QueryList<DtColDirective<T>>;

  // ── Internal Signals (Вместо мутаций) ─────────────────────
  readonly activeSorts = signal<readonly SortConfig[]>([]);
  readonly currentPage = signal(1);
  readonly currentPageSize = signal(25);
  readonly orderedCols = signal<readonly DtColDirective<T>[]>([]);

  // ── Computed: Data Pipeline ───────────────────────────────

  // Таблица больше не фильтрует! Только сортирует то, что дали.
  readonly ds = computed(() => {
    const sorts = this.activeSorts();
    const rawData = this.data();

    if (sorts.length === 0) return [...rawData];

    const sorted = [...rawData];
    sorted.sort((a, b) => {
      for (const sort of sorts) {
        // ✅ noPropertyAccessFromIndexSignature
        const aVal = a[sort.field];
        const bVal = b[sort.field];

        let comparison: number;
        if (typeof aVal === 'string' && typeof bVal === 'string') {
          comparison = aVal.localeCompare(bVal);
        } else if (typeof aVal === 'number' && typeof bVal === 'number') {
          comparison = aVal - bVal;
        } else {
          comparison = String(aVal ?? '').localeCompare(String(bVal ?? ''));
        }

        if (comparison !== 0) {
          return sort.direction === 'desc' ? comparison * -1 : comparison;
        }
      }
      return 0;
    });
    return sorted;
  });

  readonly displayCols = computed(() => {
    const ordered = this.orderedCols();
    if (ordered.length > 0) {
      return ordered; // Возвращаем ссылку на массив из сигнала!
    }
    return this.cols ? this.cols.toArray() : [];
  });

  // Считаем страницы для UI Пагинатора
  readonly dtTotalPages = computed(() => {
    const total = this.dtTotal();
    const size = this.dtPageSize();
    if (size <= 0) return 1;
    return Math.max(1, Math.ceil(total / size));
  });

  pSize: pData[] = [
    { size: 5, label: '5' }, { size: 10, label: '10' },
    { size: 15, label: '15' }, { size: 25, label: '25' },
    { size: 35, label: '35' }, { size: 50, label: '50' },
    { size: 100, label: '100' }, { size: 200, label: '200'}
  ];


  // ── Getters для шаблона ───────────────────────────────────
  get getColsWidthStyle(): string {
    return this.displayCols().map(col => col.width() || '1fr').join(' ');
  }

  // ── Lifecycle ─────────────────────────────────────────────
  ngAfterContentInit(): void {
    this.orderedCols.set(this.cols.toArray());
    this.currentPageSize.set(this.dtPageSize());
  }

  // ── Actions ───────────────────────────────────────────────
  doSelChange(row: DataRow<T> | undefined): void {
    this.selChange.emit(row);
  }

  getSortDirection(field: string): 'asc' | 'desc' | undefined {
    return this.activeSorts().find(s => s.field === field)?.direction;
  }

  getSortPriority(field: string): number {
    return this.activeSorts().find(s => s.field === field)?.priority ?? 0;
  }

  // ✅ Убрали cdRef! Сигнал orderedCols сам триггерит перерисовку
  onColumnDrop(event: CdkDragDrop<DtColDirective<T>[]>): void {
    const currentCols = [...this.orderedCols()];
    moveItemInArray(currentCols, event.previousIndex, event.currentIndex);
    this.orderedCols.set(currentCols);

    this.columnsReordered.emit({
      previousIndex: event.previousIndex,
      currentIndex: event.currentIndex,
      columns: currentCols
    });
  }

  onSort(col: DtColDirective<T>): void {
    if (!col.sortable()) return;

    const field = col.field();
    const currentSorts = [...this.activeSorts()];
    const existingIndex = currentSorts.findIndex(s => s.field === field);

    if (existingIndex >= 0) {
      const existing = currentSorts[existingIndex];
      if (existing.direction === 'asc') {
        currentSorts[existingIndex] = { ...existing, direction: 'desc' };
      } else {
        currentSorts.splice(existingIndex, 1);
        currentSorts.forEach((s, i) => { s.priority = i + 1; });
      }
    } else {
      currentSorts.push({
        field: field,
        direction: 'asc',
        priority: currentSorts.length + 1
      });
    }

    this.activeSorts.set(currentSorts);
    this.currentPage.set(1); // При сортировке на 1 страницу

    // ✅ Стреляем выходами, чтобы родитель (Store) дал новые данные, если remote
    this.sortChange.emit(currentSorts);
    this.pageChange.emit(1);
  }

  doPageSizeChange(size: number): void {
    this.currentPageSize.set(size);
    this.currentPage.set(1);

    this.pageSizeChange.emit(size);
    this.pageChange.emit(1);
  }

  doPageChange(act: string): void {
    const total = this.dtTotalPages();
    const curr = this.currentPage();

    let newPage = curr;
    switch (act) {
      case 'next': newPage = Math.min(curr + 1, total); break;
      case 'prev': newPage = Math.max(curr - 1, 1); break;
      case 'first': newPage = 1; break;
      case 'last': newPage = total; break;
    }

    if (newPage !== curr) {
      this.currentPage.set(newPage);
      this.pageChange.emit(newPage);
    }
  }
}
