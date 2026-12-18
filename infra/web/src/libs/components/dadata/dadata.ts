import {
  Component,
  forwardRef,
  ChangeDetectionStrategy,
  inject,
  OnInit,
  ElementRef,
  ViewChild,
  HostListener,
  Inject,
  input,
  output,
  signal,
  computed
} from '@angular/core';
import { CommonModule, DOCUMENT } from '@angular/common';
import {
  ControlValueAccessor,
  NG_VALUE_ACCESSOR,
  NG_VALIDATORS,
  Validator,
  AbstractControl,
  ValidationErrors,
  ReactiveFormsModule
} from '@angular/forms';
import { Subject } from 'rxjs';
import { debounceTime, distinctUntilChanged } from 'rxjs/operators';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { DaDataService } from './services/dadata.service';
import { DaDataType } from './enums/dadata.enum';
import {
  DaDataSuggestion,
  DaDataConfig,
  DaDataConfigDefault
} from './models/dadata.models';

@Component({
  selector: 'afr-dadata',
  imports: [
    CommonModule,
    ReactiveFormsModule,
    FontAwesomeModule
  ],
  templateUrl: './dadata.html',
  styleUrl: './dadata.scss',
  changeDetection: ChangeDetectionStrategy.OnPush,
  providers: [{
    provide: NG_VALUE_ACCESSOR,
    useExisting: forwardRef(() => AfrDaData),
    multi: true
  }, {
    provide: NG_VALIDATORS,
    useExisting: forwardRef(() => AfrDaData),
    multi: true
  }]
})
export class AfrDaData implements ControlValueAccessor, Validator, OnInit {

  // SIGNAL INPUTS

  readonly id = input.required<string>();
  readonly wLabel = input<boolean>(false);
  readonly pLabel = input<string>('');
  readonly pLabelType = input<'static' | 'floating'>('static');
  readonly placeholder = input<string>('Введите адрес...');
  readonly config = input<DaDataConfig>(DaDataConfigDefault);

  // ⚠️ isDisabled — гибридный подход для CVA совместимости
  readonly isDisabledInput = input<boolean>(false);
  private readonly _isDisabled = signal<boolean>(false);
  protected readonly isDisabled = computed(() => this._isDisabled());

  // OUTPUT

  readonly suggestionSelected = output<DaDataSuggestion | null>();

  // CVA / VALIDATOR

  private onChangeFn: (value: string | null) => void = () => {};
  private onTouchedFn: () => void = () => {};
  protected control: AbstractControl | undefined;

  // STATE SIGNALS

  readonly isLoading = signal<boolean>(false);
  readonly suggestions = signal<DaDataSuggestion[]>([]);
  readonly selectedSuggestion = signal<DaDataSuggestion | null>(null);
  readonly inputValue = signal<string>('');
  readonly isPopupOpen = signal<boolean>(false);
  readonly activeIndex = signal<number>(-1);

  // COMPUTED SIGNALS

  protected readonly shouldShowPopup = computed(() =>
    this.isPopupOpen() && this.suggestions().length > 0
  );

  protected readonly hasActiveSuggestion = computed(() => {
    const idx = this.activeIndex();
    const list = this.suggestions();
    return idx >= 0 && idx < list.length;
  });

  protected readonly showClearButton = computed(() =>
    !!this.inputValue() && !this.isDisabled()
  );

  protected readonly dropdownIcon = computed(() =>
    this.isPopupOpen() ? 'chevron-up' : 'chevron-down'
  );

  // DOM REFERENCES

  @ViewChild('searchInput') searchInput?: ElementRef<HTMLInputElement>;
  @ViewChild('popup') popup?: ElementRef<HTMLDivElement>;

  // RXJS & SERVICES

  private readonly searchSubject = new Subject<string>();

  private readonly dataService = inject(DaDataService);
  @Inject(DOCUMENT) private readonly document = inject<Document>(DOCUMENT);

  // LIFECYCLE

  ngOnInit(): void {
    this.setupApiKey();
    this.setupSearch();
    this._isDisabled.set(this.isDisabledInput());
  }

  // PRIVATE METHODS

  private setupApiKey(): void {
    const key = this.config().apiKey;
    if (key) {
      this.dataService.setApiKey(key);
    }
  }

  private setupSearch(): void {
    this.searchSubject.pipe(
      debounceTime(this.config().delay ?? 500),
      distinctUntilChanged(),
      takeUntilDestroyed()
    ).subscribe(query => this.fetchSuggestions(query));
  }

  private fetchSuggestions(query: string): void {
    if (query.length < 3) {
      this.suggestions.set([]);
      this.isPopupOpen.set(false);
      this.isLoading.set(false);
      return;
    }

    this.isLoading.set(true);

    this.dataService.getData(
      query,
      this.config().type ?? DaDataType.address,
      this.config()
    ).pipe(
      takeUntilDestroyed()
    ).subscribe({
      next: (response) => {
        this.suggestions.set(response.suggestions);
        this.isLoading.set(false);
        this.isPopupOpen.set(response.suggestions.length > 0);
        this.activeIndex.set(-1);
      },
      error: () => {
        this.isLoading.set(false);
        this.suggestions.set([]);
        this.isPopupOpen.set(false);
      }
    });
  }

  // EVENT HANDLERS

  protected onInput(value: string): void {
    this.inputValue.set(value);
    this.searchSubject.next(value);
    this.onChangeFn(value);
  }

  protected onFocus(): void {
    this.onTouchedFn();
    if (this.suggestions().length > 0) {
      this.isPopupOpen.set(true);
    }
  }

  protected onBlur(): void {
    setTimeout(() => {
      this.isPopupOpen.set(false);
      this.activeIndex.set(-1);
    }, 150);
  }

  protected selectSuggestion(suggestion: DaDataSuggestion): void {
    this.selectedSuggestion.set(suggestion);
    this.inputValue.set(suggestion.value);
    this.onChangeFn(suggestion.value);
    this.suggestionSelected.emit(suggestion);
    this.isPopupOpen.set(false);
    this.suggestions.set([]);
  }

  protected clearSelection(): void {
    this.selectedSuggestion.set(null);
    this.inputValue.set('');
    this.onChangeFn(null);
    this.suggestionSelected.emit(null);
    this.searchInput?.nativeElement.focus();
  }

  protected onKeyDown(event: KeyboardEvent): void {
    if (!this.isPopupOpen()) return;

    switch (event.key) {
      case 'ArrowDown':
        event.preventDefault();
        this.activeIndex.update(idx =>
          Math.min(idx + 1, this.suggestions().length - 1)
        );
        this.scrollToActive();
        break;

      case 'ArrowUp':
        event.preventDefault();
        this.activeIndex.update(idx =>
          Math.max(idx - 1, -1)
        );
        this.scrollToActive();
        break;

      case 'Enter':
        event.preventDefault();
        if (this.hasActiveSuggestion()) {
          this.selectSuggestion(this.suggestions()[this.activeIndex()]);
        }
        break;

      case 'Escape':
        this.isPopupOpen.set(false);
        break;
    }
  }

  private scrollToActive(): void {
    const idx = this.activeIndex();
    if (idx < 0) return;

    const el = this.document.getElementById(`suggestion-${idx}`);
    el?.scrollIntoView({ block: 'nearest' });
  }

  @HostListener('document:click', ['$event'])
  protected onDocumentClick(event: MouseEvent): void {
    const target = event.target as HTMLElement;

    const searchEl = this.searchInput?.nativeElement;
    const popupEl = this.popup?.nativeElement;

    const isInside = searchEl?.contains(target) || popupEl?.contains(target);

    if (!isInside && this.isPopupOpen()) {
      this.isPopupOpen.set(false);
    }
  }

  // CONTROL VALUE ACCESSOR

  writeValue(value: string | null): void {
    this.inputValue.set(value ?? '');
  }

  registerOnChange(fn: (value: string | null) => void): void {
    this.onChangeFn = fn;
  }

  registerOnTouched(fn: () => void): void {
    this.onTouchedFn = fn;
  }

  setDisabledState(isDisabled: boolean): void {
    this._isDisabled.set(isDisabled);
  }

  // VALIDATOR

  validate(control: AbstractControl): ValidationErrors | null {
    this.control = control;
    return null;
  }
}

