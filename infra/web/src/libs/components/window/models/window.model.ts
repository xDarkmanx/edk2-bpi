// services/window.model.ts
export interface WindowState {
  id: string | number;
  x: number;
  y: number;
  wStyle: string;
  mode: 'simple' | 'tabs';
  activeTab?: string;
}
