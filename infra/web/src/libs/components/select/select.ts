import { CommonModule } from '@angular/common';
import {
  ChangeDetectionStrategy,
  Component,
  ContentChild,
  ElementRef,
  forwardRef,
  HostListener,
  inject,
  input,
  signal,
  computed,
  effect,
  ViewChild
} from '@angular/core';
import {
  AbstractControl,
  ControlValueAccessor,
  FormsModule,
  NG_VALIDATORS,
  NG_VALUE_ACCESSOR,
  ValidationErrors,
  Validator
} from '@angular/forms';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { SearchFilter } from '@afr/pipe';
import { SelectOptions } from './models/select.model';
import { AfrSelOptDirective } from './directives/select.directive';

@Component({
  selector: 'afr-select',
  imports: [
    CommonModule,
    FormsModule,
    FontAwesomeModule,
  ],
  providers: [{
    provide: NG_VALUE_ACCESSOR,
    useExisting: forwardRef(() => AfrSelect),
    multi: true
  },{
    provide: NG_VALIDATORS,
    useExisting: forwardRef(() => AfrSelect),
    multi: true
  }],
  templateUrl: './select.html',
  styleUrl: './select.scss',
  changeDetection: ChangeDetectionStrategy.OnPush
})
export class AfrSelect implements ControlValueAccessor, Validator {

  // ═══════════════════════════════════════════════════════════
  // SIGNAL INPUTS
  // ═══════════════════════════════════════════════════════════
  readonly id = input.required<string>();
  readonly wLabel = input(false);
  readonly sLabelType = input<'static' | 'floating'>('static');
  readonly sLabel = input('');
  readonly placeholder = input('Выберите значение');
  readonly sStyle = input('');
  readonly sPopupPos = input<'top' | 'bottom' | 'left' | 'right'>('bottom');
  readonly items = input<SelectOptions[]>([]);
  readonly bindLabel = input.required<string>();
  readonly bindValue = input<string | undefined>(undefined);
  readonly isSearcheable = input(false);
  readonly searchExcludes = input<string[]>([]);

  // Мультиселект
  readonly isMultiSelect = input(false);
  readonly maxSelected = input<number | undefined>(undefined);
  readonly showSelectAll = input(true);

  // ═══════════════════════════════════════════════════════════
  // STATE SIGNALS
  // ═══════════════════════════════════════════════════════════
  readonly isDisabled = signal(false);
  readonly selPopup = signal(false);
  readonly selectedItem = signal<SelectOptions | null>(null);
  readonly selectedItems = signal<SelectOptions[]>([]);
  readonly selectedValue = signal<unknown | null>(null);
  readonly searchTerm = signal('');
  readonly control = signal<AbstractControl | undefined>(undefined);

  // ═══════════════════════════════════════════════════════════
  // COMPUTED SIGNALS
  // ═══════════════════════════════════════════════════════════
  readonly filteredItems = computed(() => {
    const items = this.items();
    const searchable = this.isSearcheable();
    const term = this.searchTerm().trim();
    const excludes = this.searchExcludes();

    if (!searchable || !term) return items;

    return SearchFilter.filter(items, term, excludes) as SelectOptions[];
  });

  readonly hasOptionTemplate = computed(() => this.optionTemplate != null);

  // ═══════════════════════════════════════════════════════════
  // CVA CALLBACKS
  // ═══════════════════════════════════════════════════════════
  protected onChangeFn: (value: unknown | null) => void = () => {};
  protected onTouchedFn: () => void = () => {};

  // ═══════════════════════════════════════════════════════════
  // DOM REFERENCES
  // ═══════════════════════════════════════════════════════════
  @ViewChild('triggerInput') triggerInput?: ElementRef<HTMLInputElement>;
  @ContentChild(AfrSelOptDirective) optionTemplate?: AfrSelOptDirective<SelectOptions>;

  // ═══════════════════════════════════════════════════════════
  // INJECTS
  // ═══════════════════════════════════════════════════════════
  protected readonly searchFilter = inject(SearchFilter);
  private readonly elRef = inject(ElementRef);

  // ═══════════════════════════════════════════════════════════
  // EFFECTS
  // ═══════════════════════════════════════════════════════════
  constructor() {
    effect(() => {
      if (this.isDisabled()) {
        this.selPopup.set(false);
      }
    });
  }

  // ═══════════════════════════════════════════════════════════
  // PUBLIC METHODS
  // ═══════════════════════════════════════════════════════════

  focusInput(): void {
    if (!this.isDisabled() && this.triggerInput) {
      this.triggerInput.nativeElement.focus();
    }
  }

  @HostListener('document:click', ['$event'])
  onDocumentClick(event: Event): void {
    const target = event.target as HTMLElement;
    const hostEl = this.elRef.nativeElement;

    if (!hostEl.contains(target)) {
      this.selPopup.set(false);
    }
  }

  @HostListener('document:keydown.escape', ['$event'])
  onEscape(event: Event): void {
    if (this.selPopup()) {
      this.selPopup.set(false);
      event.preventDefault();
    }
  }

  toggleSelect(): void {
    if (this.isDisabled()) return;

    this.selPopup.update(open => !open);
    if (this.selPopup()) {
      this.onTouchedFn();
    }
  }

  getItemLabel(item: SelectOptions): string {
    const label = item[this.bindLabel()];
    return label !== undefined ? String(label) : '';
  }

  getItemValue(item: SelectOptions): unknown {
    const bindVal = this.bindValue();
    if (bindVal) {
      return item[bindVal];
    }
    return item;
  }

  isItemSelected(item: SelectOptions): boolean {
    if (this.isMultiSelect()) {
      return this.selectedItems().some(selected =>
        this.compareItems(selected, item)
      );
    }

    const value = this.selectedValue();
    if (!value) return false;
    return this.compareItemsValue(item, value);
  }

  handleItemClick(item: SelectOptions): void {
    if (item.disabled) return;

    if (this.isMultiSelect()) {
      this.toggleItem(item);
    } else {
      this.selectSingleItem(item);
    }
  }

  toggleItem(item: SelectOptions): void {
    const isSelected = this.isItemSelected(item);
    const currentItems = this.selectedItems();
    const max = this.maxSelected();

    if (isSelected) {
      this.selectedItems.set(
        currentItems.filter(selected => !this.compareItems(selected, item))
      );
    } else {
      if (max && currentItems.length >= max) return;
      this.selectedItems.set([...currentItems, item]);
    }

    this.updateValue();
  }

  selectSingleItem(item: SelectOptions): void {
    this.selectedItem.set(item);
    this.selectedItems.set([item]);
    const value = this.getItemValue(item);
    this.selectedValue.set(value);
    this.onChangeFn(value);
    this.selPopup.set(false);
  }

  removeSelectedItem(event: Event, item: SelectOptions): void {
    event.stopPropagation();
    event.preventDefault();

    this.selectedItems.set(
      this.selectedItems().filter(selected => !this.compareItems(selected, item))
    );
    this.updateValue();
  }

  updateValue(): void {
    if (this.isMultiSelect()) {
      const value = this.selectedItems().map(item => this.getItemValue(item));
      this.onChangeFn(value);
    } else {
      const items = this.selectedItems();
      const value = items[0] ? this.getItemValue(items[0]) : null;
      this.selectedValue.set(value);
      this.onChangeFn(value);
    }
  }

  getOptionContext(item: SelectOptions, index: number) {
    return {
      $implicit: item,
      index: index,
      selected: this.isItemSelected(item),
      disabled: item.disabled === true
    };
  }

  clearSearch(): void {
    this.searchTerm.set('');
  }

  onSearchInput(value: string): void {
    this.searchTerm.set(value.trim());
  }

  toggleSelectAll(): void {
    const allItems = this.items();
    // Убраны неиспользуемые bindLabel/bindVal — compareItems использует this.bindValue()
    const max = this.maxSelected();

    const allSelectable = allItems.filter(item => !item.disabled);
    const allSelected = this.areAllSelected();
    const currentSelected = this.selectedItems();

    if (allSelected) {
      this.selectedItems.set(
        currentSelected.filter(item =>
          item.disabled || !allSelectable.some(selectable =>
            this.compareItems(selectable, item)
          )
        )
      );
    } else {
      const notSelected = allSelectable.filter(item =>
        !currentSelected.some(selected =>
          this.compareItems(selected, item)
        )
      );

      if (max) {
        const canSelect = max - currentSelected.length;
        if (canSelect > 0) {
          this.selectedItems.set([...currentSelected, ...notSelected.slice(0, canSelect)]);
        }
      } else {
        this.selectedItems.set([...currentSelected, ...notSelected]);
      }
    }

    this.updateValue();
  }

  areAllSelected(): boolean {
    const selectable = this.items().filter(item => !item.disabled);
    if (selectable.length === 0) return false;

    return selectable.every(item =>
      this.selectedItems().some(selected =>
        this.compareItems(selected, item)
      )
    );
  }

  // ═══════════════════════════════════════════════════════════
  // PRIVATE HELPERS
  // ═══════════════════════════════════════════════════════════

  private compareItems(a: SelectOptions, b: SelectOptions): boolean {
    const bindVal = this.bindValue();
    if (bindVal) {
      return a[bindVal] === b[bindVal];
    }
    return JSON.stringify(a) === JSON.stringify(b);
  }

  private compareItemsValue(item: SelectOptions, value: unknown): boolean {
    const bindVal = this.bindValue();
    if (bindVal) {
      return item[bindVal] === value;
    }
    return JSON.stringify(item) === JSON.stringify(value);
  }

  private handleMultiWriteValue(value: unknown | null): void {
    const items = this.items();
    const bindLabel = this.bindLabel();
    const bindVal = this.bindValue();

    if (!Array.isArray(value) || value.length === 0) {
      this.selectedItems.set([]);
      return;
    }

    const selected = value.map(val => {
      if (bindVal && typeof val !== 'object') {
        return items.find(item => item[bindVal] === val) || { [bindLabel]: String(val) };
      }
      return items.find(item =>
        JSON.stringify(item) === JSON.stringify(val)
      ) || val as SelectOptions;
    }).filter((item): item is SelectOptions => item && !item.disabled);

    this.selectedItems.set(selected);
  }

  private handleSingleWriteValue(value: unknown | null): void {
    const items = this.items();
    const bindVal = this.bindValue();

    this.selectedValue.set(value);

    if (value == null) {
      this.selectedItem.set(null);
      this.selectedItems.set([]);
      return;
    }

    // Упрощённая логика — found используется сразу в двух .set()
    const found = bindVal && typeof value !== 'object'
      ? items.find(item => item[bindVal] === value && !item.disabled) ?? null
      : items.find(item => JSON.stringify(item) === JSON.stringify(value) && !item.disabled) ?? null;

    this.selectedItem.set(found);
    this.selectedItems.set(found ? [found] : []);
  }

  // ═══════════════════════════════════════════════════════════
  // CONTROL VALUE ACCESSOR
  // ═══════════════════════════════════════════════════════════

  writeValue(value: unknown | null): void {
    if (this.isMultiSelect()) {
      this.handleMultiWriteValue(value);
    } else {
      this.handleSingleWriteValue(value);
    }
  }

  registerOnChange(fn: (value: unknown | null) => void): void {
    this.onChangeFn = fn;
  }

  registerOnTouched(fn: () => void): void {
    this.onTouchedFn = fn;
  }

  setDisabledState(isDisabled: boolean): void {
    this.isDisabled.set(isDisabled);
  }

  // ═══════════════════════════════════════════════════════════
  // VALIDATOR
  // ═══════════════════════════════════════════════════════════

  validate(control: AbstractControl): ValidationErrors | null {
    this.control.set(control);
    return null;
  }
}
