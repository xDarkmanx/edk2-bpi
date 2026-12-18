import {
  Component,
  ElementRef,
  AfterViewInit,
  OnDestroy,
  effect,
  input,
  viewChild,
} from '@angular/core';
import {
  createChart,
  ColorType,
  HistogramSeries,
  CrosshairMode,
  type IChartApi,
  type ISeriesApi,
  type Time,
} from 'lightweight-charts';

import { ActivityDay } from './models/activity-day';

const INTENSITY_COLORS = [
  '#bae6fd',
  '#7dd3fc',
  '#38bdf8',
  '#0ea5e9',
  '#0284c7',
];

function intensityColor(count: number): string {
  if (count <= 0) return INTENSITY_COLORS[0];
  if (count <= 2) return INTENSITY_COLORS[1];
  if (count <= 5) return INTENSITY_COLORS[2];
  if (count <= 10) return INTENSITY_COLORS[3];
  return INTENSITY_COLORS[4];
}

@Component({
  selector: 'afr-activity-chart',
  templateUrl: './activity-chart.html',
  styleUrl: './activity-chart.scss',
})
export class AfrActivityChart implements AfterViewInit, OnDestroy {
  readonly data = input.required<readonly ActivityDay[]>();

  private readonly container = viewChild.required<ElementRef<HTMLDivElement>>('chartContainer');

  private chart: IChartApi | null = null;
  private series: ISeriesApi<'Histogram'> | null = null;
  private resizeObs?: ResizeObserver;

  constructor() {
    effect(() => {
      this.data();
      if (this.series) {
        this.applyData();
      }
    });
  }

  ngAfterViewInit(): void {
    const el = this.container().nativeElement;

    this.chart = createChart(el, {
      width: el.clientWidth,
      height: 256,
      layout: {
        background: { type: ColorType.Solid, color: '#ffffff' },
        textColor: '#64748b',
        fontSize: 12,
      },
      grid: {
        vertLines: { visible: false },
        horzLines: { color: '#f1f5f9' },
      },
      rightPriceScale: { visible: false },
      timeScale: {
        borderVisible: false,
        timeVisible: false,
        fixLeftEdge: true,
        fixRightEdge: true,
      },
      crosshair: {
        mode: CrosshairMode.Normal,
        vertLine: { visible: false },
        horzLine: { visible: false },
      },
      handleScale: false,
      handleScroll: false,
    });

    this.series = this.chart.addSeries(HistogramSeries, {
      priceFormat: { type: 'volume' },
      priceScaleId: '',
    });

    this.series.priceScale().applyOptions({
      scaleMargins: { top: 0.1, bottom: 0 },
    });

    this.applyData();

    this.resizeObs = new ResizeObserver(() => {
      this.chart?.applyOptions({ width: el.clientWidth });
    });
    this.resizeObs.observe(el);
  }

  private applyData(): void {
    if (!this.series || !this.chart) return;
    const days = this.data();
    if (days.length === 0) return;

    this.series.setData(
      days.map(d => ({
        time: d.date as Time,
        value: d.count,
        color: intensityColor(d.count),
      })),
    );
    this.chart.timeScale().fitContent();
  }

  ngOnDestroy(): void {
    this.resizeObs?.disconnect();
    this.chart?.remove();
    this.chart = null;
    this.series = null;
  }
}
