import {
  Component,
  inject,

  input,
  output,
  effect,

  AfterViewInit,
  OnDestroy,

  QueryList,
  ViewChild,
  ViewChildren,
  ViewContainerRef,
  TemplateRef,
  ChangeDetectorRef,
  EmbeddedViewRef
} from '@angular/core';
import { NgTemplateOutlet, NgClass } from '@angular/common';
import { DtColDirective } from '../directives/datatable-directive';

import { DataRow, GroupedData } from '../models/datatable.model';

import {
  FontAwesomeModule
} from '@fortawesome/angular-fontawesome';

@Component({
  selector: 'afr-datatable-group',
  imports: [
    NgTemplateOutlet,
    NgClass,
    FontAwesomeModule,
  ],
  templateUrl: './group.html',
  styleUrl: './group.scss'
})
export class AfrDataTableGroup<T extends { [key: string]: unknown } = { [key: string]: unknown }> implements AfterViewInit, OnDestroy {
  // Input Signal
  readonly tblBodyStyle = input<string>('');
  readonly columns = input.required<readonly DtColDirective<T>[]>();
  readonly data = input.required<DataRow<T>[]>();
  readonly gTag = input.required<string>();
  readonly doSelect = input(true);

  // Output Signal
  readonly selChange = output<DataRow<T> | undefined>();

  ds: GroupedData<T>[] = [];
  currSel: DataRow<T> | undefined = undefined;
  gLen = 0;

  @ViewChildren('tblGroups', { read: ViewContainerRef }) tblGroups!: QueryList<ViewContainerRef>;
  @ViewChild('tblRow') tblRow!: TemplateRef<{ row: DataRow<T> }>;

  private isViewReady = false;
  private renderIntervals: number[] = [];
  private createdViews: EmbeddedViewRef<{ row: DataRow<T> }>[][] = [];
  private cdRef = inject(ChangeDetectorRef);

  constructor() {
    effect(() => {
      const data = this.data();
      const cols = this.columns();
      const gTag = this.gTag();

      if (cols.length > 0 && gTag) {
        this.doDataProcess(data, gTag);
      }
    });

    effect(() => {
      this.tblBodyStyle();
      if (this.isViewReady && this.createdViews.length > 0) {
        this.updateGridStyles();
      }
    });
  }

  ngAfterViewInit(): void {
    this.isViewReady = true;

    this.tblGroups.changes.subscribe(() => {
      if (this.isViewReady) {
        this.doRenderProcess();
      }
    });

    this.doRenderProcess();
  }

  private doDataProcess(data: DataRow<T>[], gTag: string): void {
    const groups = data.reduce((acc, item) => {
      const key = String(item[gTag]);
      (acc[key] ||= []).push(item);

      return acc;
    }, {} as { [key: string]: DataRow<T>[] });

    this.ds = Object.entries(groups).map(([tag, items]) => ({
      tag: tag,
      isCollapse: false,
      items: items
    }));

    if (this.gLen === this.ds.length) {
      if (this.isViewReady) {
        this.doRenderProcess();
      }
    } else {
      this.gLen = this.ds.length;
    }
  }

  private doRenderProcess(): void {
    if (!this.tblGroups || this.tblGroups.length === 0) return;
    if (this.ds.length === 0) return;

    this.clearAllContainers();

    const itemsAtOnce = 30;
    const timeInterval = 15;
    const containers = this.tblGroups.toArray();

    this.ds.forEach((gData, idx) => {
      let cIndex = 0;
      const container = containers[idx];

      if (!container) {
        console.warn(`Container for group index ${idx} is undefined`);
        return;
      }

      container.clear();

      const interval = setInterval(() => {
        const nextIndex = cIndex + itemsAtOnce;

        for (let i = cIndex; i < nextIndex; i++) {
          if (i >= gData.items.length) {
            clearInterval(interval);
            break;
          }

          const viewRef = container.createEmbeddedView(this.tblRow, { row: { ...gData.items[i] } });
          (this.createdViews[idx] ||= []).push(viewRef);

          this.applyGridStyleToView(viewRef);
        }
        cIndex += itemsAtOnce;
      }, timeInterval);

      this.renderIntervals.push(interval);
    });
  }

  private clearAllContainers(): void {
    this.stopAllIntervals();

    if (this.tblGroups) {
      this.tblGroups.forEach(container => {
        if (container) {
          container.clear()
        };
      });
    }
    this.createdViews = [];
  }

  private stopAllIntervals(): void {
    this.renderIntervals.forEach(id => clearInterval(id));
    this.renderIntervals = [];
  }

  private updateGridStyles(): void {
    this.createdViews.forEach(groupViews => {
      groupViews?.forEach(viewRef => this.applyGridStyleToView(viewRef));
    });
    this.cdRef.detectChanges();
  }

  private applyGridStyleToView(viewRef: EmbeddedViewRef<{ row: DataRow<T> }>): void {
    const rowElement = viewRef?.rootNodes?.[0] as HTMLElement;
    if (rowElement?.style) {
      rowElement.style.gridTemplateColumns = this.tblBodyStyle();
    }
  }

  doCollapseGroup(idx: number): void {
    this.ds[idx].isCollapse = !this.ds[idx].isCollapse;
  }

  doSelChange(row: DataRow<T>): void {
    if (!this.doSelect()) return;
    this.currSel = this.currSel === row ? undefined : row;
    this.selChange.emit(this.currSel);
  }

  ngOnDestroy(): void {
    this.clearAllContainers();
  }
}
