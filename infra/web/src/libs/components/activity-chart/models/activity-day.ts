/**
 * Модель дня активности (contributions) — принадлежит компоненту activity-chart.
 * Heatmap использует ту же модель (переиспользуется через барель @afr/components).
 */
export interface ActivityDay {
  readonly date: string;
  readonly count: number;
}
