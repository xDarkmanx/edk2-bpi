import { Component, computed, input, signal } from '@angular/core';
import { CommonModule } from '@angular/common';
import { ControlValueAccessor, NG_VALUE_ACCESSOR } from '@angular/forms';

@Component({
  selector: 'afr-textarea',
  imports: [CommonModule],
  templateUrl: './textarea.html',
  styleUrl: './textarea.scss',
  providers: [{
    provide: NG_VALUE_ACCESSOR,
    useExisting: AfrTextArea,
    multi: true
  }]
})
export class AfrTextArea implements ControlValueAccessor {
  readonly id = input.required<string>();
  readonly wLabel = input<boolean>(false);
  readonly iLabel = input<string>('');
  readonly iLabelType = input<'floating' | 'static'>('static');
  readonly placeholder = input<string>('');
  readonly rows = input<number>(4);
  readonly errorMsg = input<string | null>(null);

  // ── Internal State (Signals) ──────────────────────────
  protected value = signal<string>('');
  protected isFocused = signal(false);
  protected isDisabled = signal(false);
  protected isFilled = computed(() => this.value()?.trim().length > 0);

  // ── CVA Internals ─────────────────────────────────────
  private onChange: (val: string) => void = () => {};
  private onTouched: () => void = () => {};

  // ── CVA Methods ───────────────────────────────────────
  writeValue(val: string | null): void {
    this.value.set(val ?? '');
  }

  registerOnChange(fn: (val: string) => void): void {
    this.onChange = fn;
  }

  registerOnTouched(fn: () => void): void {
    this.onTouched = fn;
  }

  setDisabledState(isDisabled: boolean): void {
    this.isDisabled.set(isDisabled);
  }

  // ── Event Handlers ────────────────────────────────────
  protected onInput(evt: Event): void {
    const val = (evt.target as HTMLTextAreaElement).value;
    this.value.set(val);
    this.onChange(val); // Уведомляем форму
  }

  protected onFocus(): void {
    this.isFocused.set(true);
  }

  protected onBlur(): void {
    this.isFocused.set(false);
    this.onTouched(); // Уведомляем форму о касании
  }
}
