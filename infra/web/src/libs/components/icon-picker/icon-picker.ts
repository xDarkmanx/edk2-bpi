import { CommonModule } from '@angular/common';
import {
  Component,
  input,
  output,
  forwardRef,
  OnDestroy,
  OnInit,
  ElementRef,
  ViewChild,
  HostListener,
  effect,
  computed,
  signal,
  untracked,
  inject,
  ChangeDetectorRef
} from '@angular/core';
import {
  ControlValueAccessor,
  NG_VALUE_ACCESSOR,
  NG_VALIDATORS,
  Validator,
  AbstractControl,
  ValidationErrors
} from '@angular/forms';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { FaIconOption, FaStyle } from './models/icon-picker.model';
import { getFaIcons } from './utils/fa-icon.utils';
import { Subject } from 'rxjs';

@Component({
  selector: 'afr-icon-picker',
  imports: [CommonModule, FontAwesomeModule],
  templateUrl: './icon-picker.html',
  styleUrl: './icon-picker.scss',
  providers: [{
    provide: NG_VALUE_ACCESSOR,
    useExisting: forwardRef(() => AfrIconPicker),
    multi: true
  }, {
    provide: NG_VALIDATORS,
    useExisting: forwardRef(() => AfrIconPicker),
    multi: true
  }]
})
export class AfrIconPicker implements ControlValueAccessor, Validator, OnInit, OnDestroy {
  // ── Inputs / Output (Signals) ─────────────────────────────
  readonly id = input.required<string>();
  readonly wLabel = input(false);
  readonly iLabel = input('');
  readonly iLabelType = input<'static' | 'floating'>('static');
  readonly iStyle = input('');
  readonly styleFilter = input<FaStyle | 'all'>('all');
  readonly placeholder = input('Выберите иконку...');
  readonly iconSelected = output<FaIconOption | null>();

  // ── UI State (Signals) ────────────────────────────────────
  readonly searchTerm = signal('');
  readonly isPopupOpen = signal(false);
  readonly selectedIcon = signal<FaIconOption | null>(null);
  readonly allIcons = signal<FaIconOption[]>([]);
  readonly renderedCount = signal(0);

  readonly filteredIcons = computed(() => {
    const term = this.searchTerm().toLowerCase().trim();
    const icons = this.allIcons();
    return term ? icons.filter(i => i.label.toLowerCase().includes(term) || i.name.toLowerCase().includes(term)) : icons;
  });

  readonly visibleIcons = computed(() => {
    const filtered = this.filteredIcons();
    return filtered.slice(0, this.renderedCount());
  });

  // ── CVA / Validator (Simple properties, как в AfrInput) ──
  onChangeFn: (value: [FaStyle, string] | string | null) => void = () => {};
  onTouchedFn: () => void = () => {};
  private _control: AbstractControl | null = null;

  // ── Chunked Render ────────────────────────────────────────
  private readonly chunkSize = 50;
  private renderInterval: number | null = null;

  private cdRef = inject(ChangeDetectorRef);
  private destroy$ = new Subject<void>();

  isDisabled = false;

  // ── DI & Effects ──────────────────────────────────────────
  @ViewChild('searchInput') searchInput?: ElementRef<HTMLInputElement>;

  constructor() {
    effect(() => {
      if (this.isPopupOpen()) {
        untracked(() => setTimeout(() => this.searchInput?.nativeElement?.focus(), 0))
      }
    });

    effect(() => {
      this.filteredIcons();

      if (this.isPopupOpen()) {
        this.startChunkedRender();
      }
    });
  }

  ngOnInit(): void { this.loadIcons(); }

  private loadIcons(): void {
    const filter = this.styleFilter();
    const style: FaStyle | undefined = filter === 'all' ? undefined : filter;
    this.allIcons.set(getFaIcons(style));
    this.startChunkedRender();
  }

  private startChunkedRender(): void {
    if (this.renderInterval) { clearInterval(this.renderInterval); this.renderInterval = null; }
    this.renderedCount.set(0);
    const filtered = this.filteredIcons();
    if (!filtered.length) return;

    this.renderInterval = setInterval(() => {
      const next = Math.min(this.renderedCount() + this.chunkSize, filtered.length);
      this.renderedCount.set(next);
      if (next >= filtered.length && this.renderInterval) {
        clearInterval(this.renderInterval);
        this.renderInterval = null;
      }
    }, 10);
  }

  // ── UI Handlers ───────────────────────────────────────────
  togglePopup(): void {
    if (this.isDisabled) return;

    this.isPopupOpen.update(v => !v);
    if (this.isPopupOpen()) {
      this.onTouchedFn()
    } else {
      this.searchTerm.set('')
    }
  }

  onSearchChange(value: string): void { this.searchTerm.set(value); }

  selectIcon(icon: FaIconOption): void {
    this.selectedIcon.set(icon);
    this.onChangeFn([icon.prefix, icon.label]);
    this.iconSelected.emit(icon);
    this.isPopupOpen.set(false);
    this.searchTerm.set('');
  }

  clearSelection(): void {
    this.selectedIcon.set(null);
    this.onChangeFn(null);
    this.iconSelected.emit(null);
  }

  @HostListener('document:click', ['$event'])
  onDocumentClick(event: Event): void {
    if (!(event.target as HTMLElement).closest('afr-icon-picker') && this.isPopupOpen()) {
      this.isPopupOpen.set(false);
      this.searchTerm.set('');
    }
  }

  @HostListener('document:keydown.escape', ['$event'])
  onEscape(event: Event): void {
    if (this.isPopupOpen()) {
      this.isPopupOpen.set(false);
      event.preventDefault();
    }
  }

  // ── CVA / Validator ───────────────────────────────────────
  writeValue(value: [FaStyle, string] | string | null): void {
    const icons = this.allIcons();
    if (!icons.length) {
      setTimeout(() => this.writeValue(value), 0);
      return;
    }

    if (!value) {
      this.selectedIcon.set(null); return;
    }

    if (Array.isArray(value)) {
      this.selectedIcon.set(icons.find(i => i.prefix === value[0] && i.label === value[1]) || null)
    } else if (typeof value === 'string') {
      this.selectedIcon.set(icons.find(i => i.name === value) || null)
    } else {
      this.selectedIcon.set(null)
    }

    this.cdRef.detectChanges();
  }

  registerOnChange(fn: (value: [FaStyle, string] | string | null) => void): void { this.onChangeFn = fn; }
  registerOnTouched(fn: () => void): void { this.onTouchedFn = fn; }

  setDisabledState(isDisabled: boolean): void {
    this.isDisabled = isDisabled;
    this.cdRef.detectChanges();
  }

  validate(control: AbstractControl): ValidationErrors | null {
    this._control = control;
    return null;
  }

  // ── Getters (Как в AfrInput) ──────────────────────────────
  get control(): AbstractControl | null {
    return this._control;
  }

  get errorMessage(): string | null {
    const ctrl = this._control;

    if (!ctrl || !ctrl.invalid || !(ctrl.dirty || ctrl.touched)) {
      return null
    }

    if (ctrl.errors?.['required']) {
      return 'Это поле обязательно'
    }

    return null;
  }

  ngOnDestroy(): void {
    if (this.renderInterval) {
      clearInterval(this.renderInterval);
      this.renderInterval = null;
    }

    this.destroy$.next();
    this.destroy$.complete();
  }
}
