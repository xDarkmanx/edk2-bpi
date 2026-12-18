import {
  Component,
  OnDestroy,

  forwardRef,

  ChangeDetectionStrategy,
  ChangeDetectorRef,

  inject,
  input,
  output,
  computed,
  signal
} from '@angular/core';
import { CommonModule } from '@angular/common';
import { Subject } from 'rxjs';

import {
  ControlValueAccessor,
  NG_VALUE_ACCESSOR,
  NG_VALIDATORS,
  Validator,
  AbstractControl,
  ValidationErrors
} from '@angular/forms';

@Component({
  selector: 'afr-toggle',
  imports: [CommonModule],
  templateUrl: './toggle.html',
  styleUrl: './toggle.scss',
  changeDetection: ChangeDetectionStrategy.OnPush,
  providers: [{
    provide: NG_VALUE_ACCESSOR,
    useExisting: forwardRef(() => AfrToggle),
    multi: true
  }, {
    provide: NG_VALIDATORS,
    useExisting: forwardRef(() => AfrToggle),
    multi: true
  }]
})
export class AfrToggle implements ControlValueAccessor, Validator, OnDestroy {
  readonly id = input.required<string>();
  readonly tSize = input<'sm' | 'md' | 'lg'>('sm');
  readonly tColor = input<
    | 'red' | 'orange' | 'amber' | 'yellow' | 'lime'
    | 'green' | 'emerald' | 'teal' | 'cyan' | 'sky' | 'blue'
    | 'indigo' | 'violet' | 'purple' | 'fuchsia' | 'pink' | 'rose'
    | 'slate' | 'gray' | 'zinc' | 'neutral' | 'stone' | 'taupe'
    | 'mauve' | 'mist' | 'olive'
  >('green');

  readonly isDisabled = input(false);
  readonly checkedChange = output<boolean>();

  /**
   * Двухисточниковое состояние:
   * - `[checked]`-input — значение от родителя (без CVA);
   * - `formValue` — значение из формы (CVA writeValue).
   * Внутренний клик пишет в оба (emit + onChangeFn) и в state.
   */
  readonly checked = input(false);
  protected readonly formValue = signal<boolean | null>(null);
  protected readonly state = computed(() => this.formValue() ?? this.checked());

  onChangeFn: (value: boolean) => void = () => {};
  onTouchedFn: () => void = () => {};
  control: AbstractControl | undefined;

  private cdRef = inject(ChangeDetectorRef);
  private destroy$ = new Subject<void>();

  // ── Helpers ───────────────────────────────────────────────
  getTrackColorClasses(): string {
    if (this.isDisabled()) {
      return 'afr-track-disabled';
    }
    return `afr-track-${this.tColor()}`;
  }

  getKnobBorderClasses(): string {
    if (this.isDisabled()) {
      return 'afr-knob-disabled';
    }
    return `afr-knob-${this.tColor()}`;
  }

  onToggle(event: Event): void {
    if (this.isDisabled()) {
      event.preventDefault();
      return;
    }

    const checked = (event.target as HTMLInputElement).checked;
    this.formValue.set(checked);
    this.checkedChange.emit(checked);
    this.onChangeFn(checked);
    this.onTouchedFn();
    this.cdRef.detectChanges();
  }

  writeValue(value: boolean): void {
    this.formValue.set(!!value);
    this.cdRef.detectChanges();
  }

  registerOnChange(fn: (value: boolean) => void): void { this.onChangeFn = fn; }
  registerOnTouched(fn: () => void): void { this.onTouchedFn = fn; }

  setDisabledState(_isDisabled: boolean): void {
    this.cdRef.detectChanges();
  }

  validate(control: AbstractControl): ValidationErrors | null {
    this.control = control;
    return null;
  }

  ngOnDestroy(): void {
    this.destroy$.next();
    this.destroy$.complete();
  }
}
