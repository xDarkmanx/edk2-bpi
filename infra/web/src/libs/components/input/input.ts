import {
  Component,
  input,
  forwardRef,
  ChangeDetectorRef,
  inject,
  output
} from '@angular/core';
import { NgClass } from '@angular/common';
import {
  FormsModule,
  ControlValueAccessor,
  NG_VALUE_ACCESSOR,
  NG_VALIDATORS,
  AbstractControl,
  ValidationErrors,
  Validator
} from '@angular/forms';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { AfrInputType } from './models/input.model';
import { IconProp } from '@fortawesome/fontawesome-svg-core';

@Component({
  selector: 'afr-input',
  imports: [FormsModule, NgClass, FontAwesomeModule],
  providers: [
    {
      provide: NG_VALUE_ACCESSOR,
      useExisting: forwardRef(() => AfrInput),
      multi: true
    },
    {
      provide: NG_VALIDATORS,
      useExisting: forwardRef(() => AfrInput),
      multi: true
    }
  ],
  templateUrl: './input.html',
  styleUrl: './input.scss'
})
export class AfrInput implements ControlValueAccessor, Validator {
  readonly id = input.required<string>();
  readonly iType = input<AfrInputType>('text');

  readonly wLabel = input(false);
  readonly iLabelType = input<'static' | 'floating'>('static');
  readonly iLabel = input('');
  readonly placeholder = input('');

  readonly iStyle = input('');

  readonly prependIcon = input<IconProp | null>(null);
  readonly appendIcon = input<IconProp | null>(null);

  readonly prependClick = output<Event>();
  readonly appendClick = output<Event>();

  private cdRef = inject(ChangeDetectorRef);

  value: string | number | null = '';
  onChangeFn: (value: string | number | null) => void = () => {};
  onTouchedFn: () => void = () => {};

  private _control: AbstractControl | null = null;

  touched = false;
  isDisabled = false;

  markAsTouched(): void {
    if (!this.touched) {
      this.onTouchedFn();
      this.touched = true;
      this.cdRef.detectChanges();
    }
  }

  setDisabledState(isDisabled: boolean): void {
    this.isDisabled = isDisabled;
    this.cdRef.detectChanges();
  }

  writeValue(value: string | number | null): void {
    if (this.iType() === 'number' && typeof value === 'number') {
      this.value = value.toString();
    } else {
      this.value = value ?? '';
    }
    this.cdRef.detectChanges();
  }

  registerOnChange(fn: (value: string | number | null) => void): void {
    this.onChangeFn = fn;
  }

  registerOnTouched(fn: () => void): void {
    this.onTouchedFn = fn;
  }

  onInput(value: string): void {
    this.value = value;

    if (this.iType() === 'number') {
      const numValue = value === '' ? null : Number(value);
      const finalValue = numValue !== null && isNaN(numValue) ? null : numValue;
      this.onChangeFn(finalValue);
    } else {
      this.onChangeFn(value);
    }

    this.cdRef.detectChanges();
  }

  get control(): AbstractControl | null {
    return this._control;
  }

  validate(control: AbstractControl): ValidationErrors | null {
    this._control = control;
    return null;
  }

  get errorMessage(): string | null {
    const ctrl = this._control;

    if (!ctrl || !ctrl.invalid || !(ctrl.dirty || ctrl.touched)) {
      return null;
    }

    const errors = ctrl.errors;
    if (!errors) return null;

    if (errors['required']) return 'This field is required';
    if (errors['minlength']) {
      const e = errors['minlength'];
      return `Value length ${e.actualLength} instead of minimum ${e.requiredLength}`;
    }
    if (errors['invalidEmail']) return 'Invalid email';
    if (errors['matching']) return 'Values do not match';

    return null;
  }
}
