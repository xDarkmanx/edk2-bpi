import {
  Component,
  inject,

  input,
  output,
  effect,

  ViewChild,
  ViewContainerRef,
  TemplateRef,
  EmbeddedViewRef,
  ChangeDetectorRef,

  AfterViewInit,
  OnDestroy
} from '@angular/core';

import { NgTemplateOutlet, NgClass } from '@angular/common';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { DtColDirective } from '../directives/datatable-directive';

import { DataRow } from '../models/datatable.model';

@Component({
  selector: 'afr-datatable-legacy',
  imports: [
    NgTemplateOutlet,
    NgClass,
    FontAwesomeModule
  ],
  templateUrl: './legacy.html',
  styleUrl: './legacy.scss'
})
export class AfrDataTableLegacy<T extends { [key: string]: unknown } = { [key: string]: unknown }> implements AfterViewInit, OnDestroy {
  readonly tblBodyStyle = input<string>('');
  readonly columns = input.required<readonly DtColDirective<T>[]>();
  readonly data = input.required<DataRow<T>[]>();
  readonly doSelect = input(true);
  readonly selChange = output<DataRow<T> | undefined>();

  ds: DataRow<T>[] = [];
  currSel: DataRow<T> | undefined;

  private isViewReady = false;
  private createdViews: EmbeddedViewRef<{ row: DataRow<T>; tblBodyStyle: string }>[] = [];
  private renderInterval: number | null = null;
  private cdRef = inject(ChangeDetectorRef);

  @ViewChild('tblRow', { read: TemplateRef }) template!: TemplateRef<{ row: DataRow<T>; tblBodyStyle: string }>;
  @ViewChild('tblContainer', { read: ViewContainerRef }) container!: ViewContainerRef;

  constructor() {
    effect(() => {
      const data = this.data();
      const cols = this.columns();

      if (cols.length > 0) {
        this.ds = [ ...data ];
        if (this.isViewReady) {
          this.renderData();
        }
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

    this.clearContainer();
    this.renderData();
  }

  private clearContainer(): void {
    this.stopRenderInterval();

    if (this.container) {
      this.container.clear();
      this.createdViews = [];
    }
  }

  private renderData(): void {
    if (!this.container || !this.template) return;
    this.clearContainer();

    const itemsAtOnce = 30;
    const timeInterval = 15;
    let currentIndex = 0;

    this.renderInterval = setInterval(() => {
      const nextIndex = currentIndex + itemsAtOnce;

      for (let i = currentIndex; i < nextIndex; i++) {
        if (i >= this.ds.length) {
          this.stopRenderInterval();
          break;
        }

        const viewRef = this.container.createEmbeddedView(this.template, {
          row: { ...this.ds[i] },
          tblBodyStyle: this.tblBodyStyle()
        });

        this.createdViews.push(viewRef);
        this.applyGridStyleToView(viewRef);
      }
      currentIndex += itemsAtOnce;
    }, timeInterval);
  }

  private stopRenderInterval(): void {
    if (this.renderInterval) {
      clearInterval(this.renderInterval);
      this.renderInterval = null;
    }
  }

  private updateGridStyles(): void {
    this.createdViews.forEach(viewRef => {
      this.applyGridStyleToView(viewRef);
    });
    this.cdRef.detectChanges();
  }

  private applyGridStyleToView(viewRef: EmbeddedViewRef<{ row: DataRow<T>; tblBodyStyle: string }>): void {
    if (viewRef?.rootNodes?.[0]) {
      const rowElement = viewRef.rootNodes[0] as HTMLElement;
      if (rowElement?.style) {
        rowElement.style.gridTemplateColumns = this.tblBodyStyle();
      }
    }
  }

  doSelChange(row: DataRow<T> | undefined): void {
    if (!this.doSelect()) return;
    this.currSel = this.currSel === row ? undefined : row;
    this.selChange.emit(this.currSel);
  }

  ngOnDestroy(): void {
    this.clearContainer();
  }
}
