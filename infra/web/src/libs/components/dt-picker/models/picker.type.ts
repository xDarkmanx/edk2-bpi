// types/picker.types.ts
export type PickerMode = 'date' | 'datetime'

export interface PickerTimeValue {
  hours: number;
  minutes: number;
}

export interface PickerDateRange {
  start: Date;
  end: Date;
}

export type PickerValue = Date | PickerDateRange | null;
