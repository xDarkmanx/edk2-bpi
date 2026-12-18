// model/picker.model.ts
import { PickerMode } from "./picker.type";

export interface DateParams {
  locale?: string;
  date?: Date;
};

export interface PickerConfig {
  mode: PickerMode;
  showTime: boolean;
  phStart: string;
  phEnd: string;
  phTime: string;
  minDate: Date | null;
  maxDate: Date | null;
}

export interface PickerTimeOption {
  value: string;
  label: string;
  hours: number;
  minutes: number;
}

export interface DateInfo {
  date: Date;
  year: number;
  yearShort: string;
  month: string;
  monthShort: string;
  monthNumber: number;
  monthIndex: number;
  day: string;
  dayShort: string;
  dayNumber: number;
  dayNumberInWeek: number;
  week: number;
  timestamp: number;
}

export interface CalendarDay extends DateInfo {
  isOtherMonth: boolean;
  isWeekend: boolean;
}

export interface MonthInfo {
  month: string;
  monthShort: string;
  monthIndex: number;
  date: Date;
}

export interface MonthData {
  year: number;
  monthName: string;
  monthIndex: number;
  monthNumber: number;
  getDay: (dayNumber: number) => DateInfo;
  createMonthDays: () => DateInfo[];
  createFullCalendarDays: () => CalendarDay[];
}

export interface WeekDayInfo {
  day: string;
  dayShort: string;
  isWeekend: boolean;
}

export interface YearParams {
  locale?: string;
  year?: number;
  monthNumber?: number;
}

export interface YearData {
  month: MonthData;
  year: number;
  createYearMonths: () => DateInfo[][];
}
