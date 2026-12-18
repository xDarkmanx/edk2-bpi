import { CommonModule } from '@angular/common';
import {
  OnDestroy,
  ChangeDetectionStrategy,
  Component,
  forwardRef,
  HostListener,
  inject,
  OnInit,
  input,
  signal,
  ElementRef,
  computed
} from "@angular/core";

import {
  AbstractControl,
  ControlValueAccessor,
  FormsModule,
  NG_VALIDATORS,
  NG_VALUE_ACCESSOR,
  ValidationErrors,
  Validator
} from '@angular/forms';

import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";

import {
  createMonth,
  getWeekDayNames
} from "./utils/picker.utils";

import {
  CalendarDay,
  WeekDayInfo
} from "./models/picker.model";
import { PickerMode } from './models/picker.type';

@Component({
  selector: 'afr-dt-picker',
  imports: [
    CommonModule,
    FormsModule,
    FontAwesomeModule,
  ],
  providers: [{
    provide: NG_VALUE_ACCESSOR,
    useExisting: forwardRef(() => AfrDtPicker),
    multi: true
  },{
    provide: NG_VALIDATORS,
    useExisting: forwardRef(() => AfrDtPicker),
    multi: true
  }],
  templateUrl: './dt-picker.html',
  styleUrl: './dt-picker.scss',
  changeDetection: ChangeDetectionStrategy.OnPush
})
export class AfrDtPicker implements OnInit, OnDestroy, ControlValueAccessor, Validator {

  // ═══════════════════════════════════════════════════════════
  // SIGNAL INPUTS 
  // ═══════════════════════════════════════════════════════════
  readonly id = input.required<string>();
  readonly wLabel = input<boolean>(false);
  readonly iType = input<PickerMode>('date');
  readonly iLabelType = input<'static' | 'floating'>('static');
  readonly iLabel = input<string>('');
  readonly iStyle = input<string>('');
  readonly dateFormat = input<string | undefined>(undefined);

  // ═══════════════════════════════════════════════════════════
  // COMPUTED SIGNALS
  // ═══════════════════════════════════════════════════════════
  readonly currDateFormat = computed(() =>
    this.dateFormat() ?? (this.iType() === 'datetime' ? 'yyyy-MM-dd HH:mm' : 'yyyy-MM-dd')
  );

  // ═══════════════════════════════════════════════════════════
  // STATE SIGNALS
  // ═══════════════════════════════════════════════════════════
  readonly selectedDate = signal<Date | null>(null);
  readonly currentMonth = signal<Date>(new Date());
  readonly monthData = signal<ReturnType<typeof createMonth> | null>(null);
  readonly calendarDays = signal<CalendarDay[]>([]);
  readonly weekDays = signal<WeekDayInfo[]>([]);

  readonly dtTimePopup = signal<boolean>(false);
  readonly dtPopupType = signal<'calendar' | 'clock'>('calendar');

  // ═══════════════════════════════════════════════════════════
  // CVA / VALIDATOR SIGNALS
  // ═══════════════════════════════════════════════════════════
  protected onChangeFn: (value: Date | null) => void = () => {};
  protected onTouchedFn: () => void = () => {};
  readonly control = signal<AbstractControl | undefined>(undefined);
  readonly touched = signal<boolean>(false);
  readonly isDisabled = signal<boolean>(false);

  // ═══════════════════════════════════════════════════════════
  // DRAG STATE
  // ═══════════════════════════════════════════════════════════
  isDragging = false;
  dragMode: 'hour' | 'minute' | null = null;

  private startDragAngle = 0;
  private startDragTime = { hours: 0, minutes: 0 };
  private lastAngle = 0;
  private accumulatedDelta = 0;

  private handleDragBound = this.handleDrag.bind(this);
  private stopDragBound = this.stopDrag.bind(this);

  private elRef = inject(ElementRef);

  // ═══════════════════════════════════════════════════════════
  // LIFECYCLE
  // ═══════════════════════════════════════════════════════════
  ngOnInit(): void {
    this.updateCalendarData();
  }

  ngOnDestroy(): void {
    if (this.isDragging) {
      document.removeEventListener('mousemove', this.handleDragBound);
      document.removeEventListener('mouseup', this.stopDragBound);
      this.isDragging = false;
      this.dragMode = null;
      this.accumulatedDelta = 0;
      this.lastAngle = 0;
    }
  }

  // ═══════════════════════════════════════════════════════════
  // CALENDAR LOGIC
  // ═══════════════════════════════════════════════════════════
  private updateCalendarData(): void {
    const month = this.currentMonth();
    const created = createMonth({ date: month });
    this.monthData.set(created);
    this.calendarDays.set(created.createFullCalendarDays());
    this.weekDays.set(getWeekDayNames(1));
  }

  toggleCalendar(): void {
    this.dtTimePopup.update(open => !open);
    if (this.dtTimePopup()) {
      if (!this.selectedDate()) {
        this.selectedDate.set(new Date());
        this.currentMonth.set(new Date());
        this.updateCalendarData();
      }
    }
  }

  navigateMonth(delta: number): void {
    const current = this.currentMonth();
    const newDate = new Date(current.getFullYear(), current.getMonth() + delta, 1);
    this.currentMonth.set(newDate);
    this.updateCalendarData();
  }

  navigateYear(delta: number): void {
    const current = this.currentMonth();
    const newDate = new Date(current.getFullYear() + delta, current.getMonth(), 1);
    this.currentMonth.set(newDate);
    this.updateCalendarData();
  }

  isSelected(day: CalendarDay): boolean {
    const date = this.selectedDate();
    if (!date) return false;

    return day.date.getDate() === date.getDate() &&
          day.date.getMonth() === date.getMonth() &&
          day.date.getFullYear() === date.getFullYear();
  }

  changePopupType(): void {
    this.dtPopupType.update(type => type === 'calendar' ? 'clock' : 'calendar');
  }

  // ═══════════════════════════════════════════════════════════
  // CLOCK GETTERS/SETTERS
  // ═══════════════════════════════════════════════════════════
  getHourPositionX(hour: number): number {
    return 100 + 70 * Math.cos((hour * 30 - 90) * Math.PI / 180);
  }

  getHourPositionY(hour: number): number {
    return 100 + 70 * Math.sin((hour * 30 - 90) * Math.PI / 180) + 5;
  }

  getHourAngle(): number {
    const date = this.selectedDate();
    const hours24 = date?.getHours() ?? new Date().getHours();
    const minutes = date?.getMinutes() ?? new Date().getMinutes();
    return (hours24 % 12) * 30 + minutes * 0.5;
  }

  getMinuteAngle(): number {
    return this.currentMinutes * 6;
  }

  get currentHours(): number {
    return this.selectedDate()?.getHours() ?? new Date().getHours();
  }

  set currentHours(hours: number) {
    const current = this.selectedDate();
    if (!current) {
      this.selectedDate.set(new Date());
    } else {
      current.setHours(hours);
      this.selectedDate.set(new Date(current.getTime()));
      this.onChangeFn(this.selectedDate());
    }
  }

  get currentMinutes(): number {
    return this.selectedDate()?.getMinutes() ?? new Date().getMinutes();
  }

  set currentMinutes(minutes: number) {
    const current = this.selectedDate();
    if (!current) {
      this.selectedDate.set(new Date());
    } else {
      current.setMinutes(minutes);
      this.selectedDate.set(new Date(current.getTime()));
      this.onChangeFn(this.selectedDate());
    }
  }

  // ═══════════════════════════════════════════════════════════
  // DRAG LOGIC
  // ═══════════════════════════════════════════════════════════
  startDrag(event: MouseEvent, mode: 'hour' | 'minute'): void {
    event.preventDefault();
    event.stopPropagation();

    const currentDate = this.selectedDate();
    if (!currentDate) return;

    this.isDragging = true;
    this.dragMode = mode;

    this.startDragAngle = this.getMouseAngle(event);
    this.lastAngle = this.startDragAngle;
    this.accumulatedDelta = 0;

    this.startDragTime = {
      hours: currentDate.getHours(),
      minutes: currentDate.getMinutes()
    };

    document.addEventListener('mousemove', this.handleDragBound);
    document.addEventListener('mouseup', this.stopDragBound);
  }

  private getMouseAngle(event: MouseEvent): number {
    const svgElement = (event.target as Element).closest('svg');
    if (!svgElement) return 0;

    const rect = svgElement.getBoundingClientRect();
    const centerX = rect.left + rect.width / 2;
    const centerY = rect.top + rect.height / 2;
    const mouseX = event.clientX - centerX;
    const mouseY = event.clientY - centerY;

    let angle = Math.atan2(mouseY, mouseX) * (180 / Math.PI);
    if (angle < 0) angle += 360;

    return angle;
  }

  handleDrag(event: MouseEvent): void {
    if (!this.isDragging || !this.dragMode) return;
    const currentDate = this.selectedDate();
    if (!currentDate) return;

    const currentAngle = this.getMouseAngle(event);
    const deltaAngle = currentAngle - this.startDragAngle;

    let normalizedDelta = deltaAngle;
    if (deltaAngle > 180) normalizedDelta -= 360;
    if (deltaAngle < -180) normalizedDelta += 360;

    if (this.dragMode === 'hour') {
      let delta = currentAngle - this.lastAngle;
      if (delta > 180) delta -= 360;
      if (delta < -180) delta += 360;

      this.accumulatedDelta += delta;
      this.lastAngle = currentAngle;

      const hourDelta = Math.round(this.accumulatedDelta / 30);
      let newHours = this.startDragTime.hours + hourDelta;
      newHours = ((newHours % 24) + 24) % 24;

      const newDate = new Date(currentDate.getTime());
      newDate.setHours(newHours);
      this.selectedDate.set(newDate);
      this.onChangeFn(this.selectedDate());
    } else if (this.dragMode === 'minute') {
      const minuteDelta = normalizedDelta / 6;
      const newMinutes = this.startDragTime.minutes + minuteDelta;
      const roundedMinutes = Math.round(newMinutes);
      const prevMinutes = this.currentMinutes;

      this.currentMinutes = ((roundedMinutes % 60) + 60) % 60;

      if (prevMinutes === 59 && this.currentMinutes === 0) {
        let newHours = this.currentHours + 1;
        if (newHours >= 24) newHours = 0;
        this.currentHours = newHours;
      } else if (prevMinutes === 0 && this.currentMinutes === 59) {
        let newHours = this.currentHours - 1;
        if (newHours < 0) newHours = 23;
        this.currentHours = newHours;
      }
    }
  }

  stopDrag(): void {
    this.isDragging = false;
    this.dragMode = null;
    document.removeEventListener('mousemove', this.handleDragBound);
    document.removeEventListener('mouseup', this.stopDragBound);
    this.accumulatedDelta = 0;
    this.lastAngle = 0;

    const currentDate = this.selectedDate();
    if (currentDate) {
      this.selectedDate.set(new Date(currentDate.getTime()));
    }
  }

  // ═══════════════════════════════════════════════════════════
  // SELECTION & HOST LISTENERS
  // ═══════════════════════════════════════════════════════════
  selectDay(day: CalendarDay): void {
    if (day.isOtherMonth) return;

    const currentDate = this.selectedDate();
    const h = currentDate?.getHours() ?? new Date().getHours();
    const m = currentDate?.getMinutes() ?? new Date().getMinutes();

    const newDate = new Date(day.date);
    newDate.setHours(h, m);

    this.selectedDate.set(newDate);
    this.onChangeFn(newDate);
    this.onTouchedFn();
  }

  @HostListener('document:keyup.enter')
  onEnterKey(): void {
    if (this.dtTimePopup()) {
      this.dtTimePopup.set(false);
      this.dtPopupType.set('calendar');
    }
  }

  @HostListener('document:keydown.escape', ['$event'])
  onEscape(event: Event): void {
    if (this.dtTimePopup()) {
      this.dtTimePopup.set(false);
      this.dtPopupType.set('calendar');
      event.preventDefault();
    }
  }

  @HostListener('document:click', ['$event'])
  onOutsideClick(event: MouseEvent): void {
    if (!this.dtTimePopup()) return;

    const target = event.target as Node;
    const isClickInside = this.elRef.nativeElement.contains(target);

    if (!isClickInside) {
      this.dtTimePopup.set(false);
      this.dtPopupType.set('calendar');
    }
  }

  // ═══════════════════════════════════════════════════════════
  // CVA / VALIDATOR IMPLEMENTATION
  // ═══════════════════════════════════════════════════════════
  setDisabledState(isDisabled: boolean): void {
    this.isDisabled.set(isDisabled);
  }

  writeValue(value: Date | string | number | null | undefined): void {
    if (value == null || (typeof value === 'string' && value.trim() === '')) {
      this.selectedDate.set(null);
      this.currentMonth.set(new Date());
      this.updateCalendarData();
      return;
    }

    let date: Date;
    if (value instanceof Date) {
      date = isNaN(value.getTime()) ? new Date() : new Date(value);
    } else if (typeof value === 'string') {
      date = new Date(value);
      if (isNaN(date.getTime())) date = new Date();
    } else {
      date = new Date(value);
      if (isNaN(date.getTime())) date = new Date();
    }

    this.selectedDate.set(date);
    this.currentMonth.set(new Date(date.getFullYear(), date.getMonth(), 1));
    this.updateCalendarData();
  }

  registerOnChange(fn: (value: Date | null) => void): void { this.onChangeFn = fn; }
  registerOnTouched(fn: () => void): void { this.onTouchedFn = fn; }

  validate(control: AbstractControl): ValidationErrors | null {
    this.control.set(control);
    return null;
  }
}
