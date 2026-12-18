// utils/picker.utils.ts
import {
  DateParams,
  YearParams,
  DateInfo,
  MonthInfo,
  CalendarDay,
  WeekDayInfo,
  MonthData,
  YearData
} from "../models/picker.model";

// Добавим функцию сюда
export const getYearsInterval = (year: number): number[] => {
  const startYear = Math.floor(year / 10) * 10;
  return [...Array(10)].map((_, index) => startYear + index);
}

// Date Utils
export const getWeekNumber = (date: Date): number => {
  const firstDayOfYear = new Date(date.getFullYear(), 0, 1);
  const pastDaysYear = (date.getTime() - firstDayOfYear.getTime()) / 86400000;

  return Math.ceil((pastDaysYear + firstDayOfYear.getDay() + 1) / 7);
}

export const getFirstDayOfMonth = (monthIndex: number, yearNumber: number): number => {
  return new Date(yearNumber, monthIndex, 1).getDay();
}

export const isWeekend = (dayNumberInWeek: number): boolean => {
  // 0 = Воскресенье, 6 = Суббота
  return dayNumberInWeek === 5 || dayNumberInWeek === 6;
}

export const getWeekDayNames = (
  firstWeekDay = 1,
  locale = 'default'
): WeekDayInfo[] => {
  const weekDayNames: WeekDayInfo[] = Array.from({ length: 7 });

  const date = new Date();
  weekDayNames.forEach((_, i) => {
    const { day, dayNumberInWeek, dayShort } = createDate({
      locale: locale,
      date: new Date(date.getFullYear(), date.getMonth(), date.getDate() + i)
    });

    weekDayNames[dayNumberInWeek] = {
      day: day,
      dayShort: dayShort,
      isWeekend: isWeekend(dayNumberInWeek)
    };
  })

  // Сортируем по порядку дней недели с учетом firstWeekDay
  const sortedWeekDays: WeekDayInfo[] = Array(7);
  for (let i = 0; i < 7; i++) {
    const index = (i + firstWeekDay - 1 + 7) % 7;
    sortedWeekDays[i] = weekDayNames[index];
  }

  return sortedWeekDays;
}

export const createDate = (params?: DateParams): DateInfo => {
  const d = params?.date ?? new Date();
  const locale = params?.locale ?? 'default';

  // Year
  const year = d.getFullYear();
  const yearShort = d.toLocaleDateString(locale, { year: '2-digit' });

  // Month
  const month = d.toLocaleDateString(locale, { month: 'long' });
  const monthShort = d.toLocaleDateString(locale, { month: 'short' });
  const monthNumber = d.getMonth() + 1;
  const monthIndex = d.getMonth();

  // Day
  const day = d.toLocaleDateString(locale, { weekday: 'long' });
  const dayShort = d.toLocaleDateString(locale, { weekday: 'short' });
  const dayNumber = d.getDate();

  // Изменяем расчет дня недели - теперь понедельник = 0, воскресенье = 6
  const dayNumberInWeek = (d.getDay() + 6) % 7; // Понедельник = 0, Воскресенье = 6

  // Week
  const week = getWeekNumber(d);

  // Time
  const timestamp = d.getTime();

  return {
    date: d,
    year: year,
    yearShort: yearShort,
    month: month,
    monthShort: monthShort,
    monthNumber: monthNumber,
    monthIndex: monthIndex,
    day: day,
    dayShort: dayShort,
    dayNumber: dayNumber,
    dayNumberInWeek: dayNumberInWeek,
    week: week,
    timestamp: timestamp
  };
}

// Month Utils
export const getMonthNumberOfDays = (
  monthIndex: number,
  yearNumber: number = new Date().getFullYear()
): number => {
  return new Date(yearNumber, monthIndex + 1, 0).getDate();
}

export const getMonthNames = (locale = 'default'): MonthInfo[] => {
  const monthNames: MonthInfo[] = Array.from({ length: 12 });

  const d = new Date();

  monthNames.forEach((_, i) => {
    const { month, monthIndex, monthShort, date } = createDate({
      locale: locale,
      date: new Date(d.getFullYear(), d.getMonth() + i, d.getDate())
    });

    monthNames[monthIndex] = { month: month, monthIndex: monthIndex, monthShort: monthShort, date: date };
  })

  return monthNames;
}

export const createMonth = (params?: DateParams): MonthData => {
  const date = params?.date ?? new Date();
  const locale = params?.locale ?? 'default';

  const d = createDate({ date: date, locale: locale });

  const { month: monthName, year, monthNumber, monthIndex } = d;

  const getDay = (dayNumber: number): DateInfo => {
    return createDate({ date: new Date(year, monthIndex, dayNumber), locale: locale });
  }

  const createMonthDays = (): DateInfo[] => {
    const days: DateInfo[] = [];
    const daysCount = getMonthNumberOfDays(monthIndex, year);

    for (let i = 0; i < daysCount; i++) {
      days[i] = getDay(i + 1);
    }

    return days;
  }

  const createFullCalendarDays = (): CalendarDay[] => {
    const fullDays: CalendarDay[] = [];
    const firstDay = (getFirstDayOfMonth(monthIndex, year) + 6) % 7;
    const daysInMonth = getMonthNumberOfDays(monthIndex, year);
    const daysInPrevMonth = getMonthNumberOfDays(monthIndex - 1, year);

    // Добавляем дни из предыдущего месяца
    for (let i = 0; i < firstDay; i++) {
      const dayNum = daysInPrevMonth - firstDay + i + 1;
      const prevDate = new Date(year, monthIndex - 1, dayNum);
      const dayData = createDate({ date: prevDate, locale: locale });
      fullDays.push({
        ...dayData,
        isOtherMonth: true,
        isWeekend: isWeekend(dayData.dayNumberInWeek)
      });
    }

    // Добавляем дни текущего месяца
    for (let i = 1; i <= daysInMonth; i++) {
      const dayData = getDay(i);
      fullDays.push({
        ...dayData,
        isOtherMonth: false,
        isWeekend: isWeekend(dayData.dayNumberInWeek)
      });
    }

    // Добавляем дни из следующего месяца
    const totalCells = 42;
    const remainingCells = totalCells - fullDays.length;

    for (let i = 1; i <= remainingCells; i++) {
      const nextDate = new Date(year, monthIndex + 1, i);
      const dayData = createDate({ date: nextDate, locale: locale });
      fullDays.push({
        ...dayData,
        isOtherMonth: true,
        isWeekend: isWeekend(dayData.dayNumberInWeek)
      });
    }

    return fullDays;
  };

  return {
    getDay: getDay,
    createMonthDays: createMonthDays,
    createFullCalendarDays: createFullCalendarDays,
    year: year,
    monthName: monthName,
    monthIndex: monthIndex,
    monthNumber: monthNumber
  };
}

export const createYear = (params?: YearParams): YearData => {
  const locale = params?.locale ?? 'default';
  const monthCount = 12;
  const today = createDate();

  const year = params?.year ?? today.year;

  const monthNumber = params?.monthNumber ?? today.monthNumber;
  const month = createMonth({date: new Date(year, monthNumber - 1), locale: locale});

  const getMonthDays = (monthIndex: number): DateInfo[] =>
    createMonth({date: new Date(year, monthIndex), locale: locale}).createMonthDays();

  const createYearMonths = (): DateInfo[][] => {
    const months: DateInfo[][] = [];

    for (let i = 0; i < monthCount; i++) {
      months[i] = getMonthDays(i);
    }

    return months;
  }

  return {
    createYearMonths: createYearMonths,
    month: month,
    year: year
  };
}
