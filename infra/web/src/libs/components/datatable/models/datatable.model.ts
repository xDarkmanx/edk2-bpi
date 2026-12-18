import { SelectOptions } from '@afr/components';

export type DataRow<T extends { [key: string]: unknown }> = T & {
  deleted?: boolean;
  edited?: boolean;
  added?: boolean;
};

export interface GroupedData<T extends { [key: string]: unknown }> {
  tag: string;
  isCollapse: boolean;
  items: DataRow<T>[];
}

export interface pData extends SelectOptions {
  size: number;
  label: string;
}

export interface pPageData {
  start: number;
  end: number;
}

export interface SortConfig {
  field: string;
  direction: 'asc' | 'desc';
  priority: number;
}
