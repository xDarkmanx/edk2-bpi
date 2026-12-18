import { Component, computed, inject, input, signal } from '@angular/core';

import { I18nService } from '@afr/i18n';
import { ActivityDay } from '../activity-chart/models/activity-day';

interface HeatmapCell {
  readonly key: string;
  readonly count: number;
  readonly colorIndex: number;
  readonly tooltip: string;
  readonly visible: boolean;
}

interface MonthLabel {
  readonly weekIdx: number;
  readonly label: string;
}

interface HeatmapGrid {
  readonly weeks: readonly (readonly HeatmapCell[])[];
  readonly monthLabels: readonly MonthLabel[];
  readonly width: number;
  readonly height: number;
}

const SQUARE = 11;
const GAP = 2;
const CELL = SQUARE + GAP;
const DAYS_IN_WEEK = 7;
const TRAILING = 365;
const GRID_LEFT = Math.ceil(SQUARE * 2.5);
const GRID_TOP = SQUARE + Math.floor(SQUARE / 2);

const COLOR_RANGE = [
  '#ebedf0',
  '#bae6fd',
  '#7dd3fc',
  '#38bdf8',
  '#0284c7',
];

function pad2(n: number): string {
  return n < 10 ? '0' + n : String(n);
}

function toKey(d: Date): string {
  return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())}`;
}

function parseKey(key: string): Date {
  return new Date(key + 'T00:00:00');
}

@Component({
  selector: 'afr-heatmap',
  templateUrl: './heatmap.html',
  styleUrl: './heatmap.scss',
})
export class AfrHeatmap {
  readonly data = input<readonly ActivityDay[]>([]);
  readonly totalCommits = input<number>();
  readonly totalRepos = input<number>();
  readonly currentStreak = input<number>();
  readonly longestStreak = input<number>();

  readonly squareSize = SQUARE;
  readonly cellSize = CELL;
  readonly gridLeft = GRID_LEFT;
  readonly gridTop = GRID_TOP;
  readonly colors = COLOR_RANGE;

  protected readonly i18n = inject(I18nService);

  protected readonly tipText = signal<string | null>(null);
  protected readonly tipX = signal(0);
  protected readonly tipY = signal(0);

  readonly grid = computed<HeatmapGrid>(() => {
    const days = this.data();
    const now = new Date();
    const start = new Date(now);
    start.setDate(start.getDate() - TRAILING);

    const padStart = start.getDay();
    const padEnd = DAYS_IN_WEEK - 1 - now.getDay();
    const weekCount = (TRAILING + 1 + padStart + padEnd) / DAYS_IN_WEEK;

    const countMap = new Map<string, number>();
    for (const d of days) {
      countMap.set(d.date, d.count);
    }

    let maxCount = 0;
    for (const d of days) {
      if (d.count > maxCount) maxCount = d.count;
    }
    const max = maxCount > 0 ? Math.ceil((maxCount / 5) * 4) : 1;

    const cursor = new Date(start);
    cursor.setDate(cursor.getDate() - padStart);

    const weeks: HeatmapCell[][] = [];
    for (let w = 0; w < weekCount; w++) {
      const week: HeatmapCell[] = [];
      for (let d = 0; d < DAYS_IN_WEEK; d++) {
        const key = toKey(cursor);
        const count = countMap.get(key) ?? 0;
        const colorIndex = count === 0
          ? 0
          : count >= max ? 4 : Math.max(1, Math.ceil((count / max) * 3));
        const visible = cursor <= now;
        const dateStr = this.formatDate(cursor);
        const tooltip = count > 0
          ? this.i18n.t('profile.activity.contributions_on', { n: String(count), date: dateStr })
          : this.i18n.t('profile.activity.no_contributions_on', { date: dateStr });

        week.push({ key: key, count: count, colorIndex: colorIndex, tooltip: tooltip, visible: visible });
        cursor.setDate(cursor.getDate() + 1);
      }
      weeks.push(week);
    }

    const monthLabels: MonthLabel[] = [];
    for (let w = 1; w < weeks.length; w++) {
      const prev = parseKey(weeks[w - 1][0].key);
      const curr = parseKey(weeks[w][0].key);
      if (prev.getMonth() !== curr.getMonth()) {
        monthLabels.push({ weekIdx: w, label: this.monthLabel(curr.getMonth()) });
      }
    }

    const width = GRID_LEFT + CELL * weekCount + GAP;
    const height = GRID_TOP + CELL * DAYS_IN_WEEK;

    return { weeks: weeks, monthLabels: monthLabels, width: width, height: height };
  });

  readonly totalLabel = computed(() => {
    const explicit = this.totalCommits();
    const total = explicit != null ? explicit : this.data().reduce((sum, d) => sum + d.count, 0);
    return this.i18n.t('profile.activity.contributions_year', { n: String(total) });
  });

  protected onCellOver(evt: MouseEvent | FocusEvent): void {
    const el = evt.target as Element;
    const tip = el.getAttribute('data-tip');
    if (!tip) return;
    const r = el.getBoundingClientRect();
    this.tipX.set(r.left + r.width / 2);
    this.tipY.set(r.top);
    this.tipText.set(tip);
  }

  protected onCellOut(): void {
    this.tipText.set(null);
  }

  protected dayLabel(dayIdx: number): string {
    const lang = this.i18n.lang();
    if (lang === 'ru') {
      return ['Вс', 'Пн', 'Вт', 'Ср', 'Чт', 'Пт', 'Сб'][dayIdx] ?? '';
    }
    return ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'][dayIdx] ?? '';
  }

  private monthLabel(monthIdx: number): string {
    const lang = this.i18n.lang();
    const locale = lang === 'ru' ? 'ru-RU' : 'en-US';
    return new Intl.DateTimeFormat(locale, { month: 'short' })
      .format(new Date(2024, monthIdx, 1));
  }

  private formatDate(d: Date): string {
    const lang = this.i18n.lang();
    const locale = lang === 'ru' ? 'ru-RU' : 'en-US';
    return new Intl.DateTimeFormat(locale, { month: 'short', day: 'numeric', year: 'numeric' })
      .format(d);
  }
}
