// core/store.ts
import { Injectable, signal, computed, Signal, DestroyRef, inject } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { Observable, forkJoin, of, tap, catchError, throwError, map } from 'rxjs';

import { BaseModel } from '@afr/common';
import { SearchFilter } from '@afr/pipe';

import {
  ModelId,
  QueryParams,
  MutableStoreChanges,
  StoreFeatureConfig,
  StoreState,
  IProxy
} from '../types/store.types';

/**
 * AfrStore — Base class for entity state management
 *
 * Provides Signals for reactive data access and CRUD operations
 * Configurable autoload, autosync, search and pagination behavior
 *
 * @template T — Model type (must extend BaseModel)
 * @template P — Proxy type (must extend IProxy<T>)
 */
@Injectable()
export abstract class AfrStore<T extends BaseModel, P extends IProxy<T>> {
  protected readonly proxy: P;

  private readonly destroyRef = inject(DestroyRef);
  private sFiletr = inject(SearchFilter);

  // ── Configuration ─────────────────────────────────────────
  readonly config: Required<StoreFeatureConfig>;

  // ── Raw Data Signals ──────────────────────────────────────
  readonly #dataSignal = signal<readonly T[]>([]);
  readonly #changes: MutableStoreChanges<T> = { added: [], updated: [], removed: [] };
  readonly #dirtySignal = signal(false);
  readonly #loadingSignal = signal(false);
  readonly #errorSignal = signal<Error | null>(null);
  readonly #totalSignal = signal<number | null>(null); // Total с сервера
  readonly #listeners = new Map<string, Set<(args: readonly unknown[]) => void>>();

  // ── Pipeline Parameters Signals ───────────────────────────
  readonly #searchQuery = signal('');
  readonly #excludedFields = signal<readonly string[]>([]);
  readonly #currentPage = signal(1);
  readonly #pageSize = signal(25);

  // ── Public Base Signals (readonly) ────────────────────────
  readonly data: Signal<readonly T[]>;
  readonly count: Signal<number>;
  readonly first: Signal<T | null>;
  readonly last: Signal<T | null>;
  readonly dirty: Signal<boolean>;
  readonly loading: Signal<boolean>;
  readonly error: Signal<Error | null>;
  readonly total: Signal<number | null>;

  // ── Public Pipeline Signals (readonly) ────────────────────
  readonly currentPage = this.#currentPage.asReadonly();
  readonly pageSize = this.#pageSize.asReadonly();
  readonly searchQuery = this.#searchQuery.asReadonly();

  /**
   * Шаг 1: Фильтрация данных.
   * Если search: false или searchMode: 'remote' — пропускаем сырые данные как есть.
   * Если local — применяет SearchFilter.
   */
  readonly #filteredData = computed(() => {
    const rawData = this.#dataSignal();
    const isLocalSearch = this.config.search && this.config.searchMode === 'local';

    if (!isLocalSearch) {
      return rawData;
    }

    const query = this.#searchQuery();
    const excludes = this.#excludedFields();

    return this.sFiletr.transform(rawData, query, excludes) as readonly T[];
  });

  /**
   * Шаг 2: Подсчет тотала для UI (Пагинатор).
   * Если пагинация remote — берем тотал с сервера.
   * Если local или пагинации нет — считаем количество отфильтрованных записей.
   */
  readonly totalItems = computed(() => {
    if (this.config.pagination && this.config.paginationMode === 'remote') {
      return this.#totalSignal() ?? 0;
    }
    return this.#filteredData().length;
  });

  /**
   * Шаг 3: Нарезка страниц (ds).
   * Если пагинация remote или её нет — отдаем отфильтрованные данные целиком.
   * Если local — режем slice() по currentPage и pageSize.
   */
  readonly ds = computed(() => {
    const data = this.#filteredData();
    const isLocalPagination = this.config.pagination && this.config.paginationMode === 'local';

    if (!isLocalPagination) {
      return data;
    }

    const page = this.#currentPage();
    const size = this.#pageSize();
    const start = (page - 1) * size;
    const end = start + size;

    return data.slice(start, end);
  });

  constructor(proxy: P, config?: StoreFeatureConfig) {
    this.proxy = proxy;

    // Configuration with deep defaults
    this.config = {
      autoload: true,
      autosync: true,
      search: false,
      searchMode: 'local',
      pagination: false,
      paginationMode: 'local',
      pageSize: 25,
      ...config
    } as Required<StoreFeatureConfig>;

    // Initialize public Base Signals
    this.data = this.#dataSignal.asReadonly();
    this.count = computed(() => this.#dataSignal().length);
    this.first = computed(() => this.#dataSignal()[0] ?? null);
    this.last = computed(() => {
      const arr = this.#dataSignal();
      return arr[arr.length - 1] ?? null;
    });
    this.dirty = this.#dirtySignal.asReadonly();
    this.loading = this.#loadingSignal.asReadonly();
    this.error = this.#errorSignal.asReadonly();
    this.total = this.#totalSignal.asReadonly();

    if (this.config.pageSize) {
      this.#pageSize.set(this.config.pageSize);
    }

    if (this.config.autoload) {
      queueMicrotask(() => {
        this.#autoLoad();
      });
    }
  }

  // ── Auto Loader ───────────────────────────────────────────
  #autoLoad(): void {
    this.setLoading(true);
    this.setError(null);

    this.load().pipe(
      takeUntilDestroyed(this.destroyRef)
    ).subscribe({
      next: () => this.setLoading(false),
      error: () => this.setLoading(false)
    });
  }

  // ── Data Pipeline Actions ─────────────────────────────────

  /**
   * Update search query and exclude fields
   *
   * @param query — Search string
   * @param excludes — Fields to ignore in local search
   */
  setSearch(query: string, excludes?: readonly string[]): void {
    this.#searchQuery.set(query);
    if (excludes) {
      this.#excludedFields.set(excludes);
    }

    if (this.config.searchMode === 'remote') {
      this.#currentPage.set(1); // При новом поиске всегда на 1 страницу
      this.load();
    }
  }

  /**
   * Change current page
   */
  setPage(page: number): void {
    this.#currentPage.set(page);

    if (this.config.paginationMode === 'remote') {
      this.load();
    }
  }

  /**
   * Change page size
   */
  setPageSize(size: number): void {
    this.#pageSize.set(size);
    this.#currentPage.set(1); // При смене размера на 1 страницу

    if (this.config.paginationMode === 'remote') {
      this.load();
    }
  }

  // ── API Methods ───────────────────────────────────────────

  /**
   * Load data from Proxy
   * Automatically appends search and pagination params if modes are 'remote'
   *
   * @param params — Additional query parameters (optional)
   * @returns Observable with array of records
   */
  load(params?: QueryParams): Observable<readonly T[]> {
    this.setLoading(true);
    this.setError(null);

    const queryParams: QueryParams = { ...params };

    // ✅ Добавляем параметры удаленного поиска
    if (this.config.search && this.config.searchMode === 'remote' && this.#searchQuery()) {
      queryParams['q'] = this.#searchQuery();
    }

    // ✅ Добавляем параметры удаленной пагинации
    if (this.config.pagination && this.config.paginationMode === 'remote') {
      queryParams['page'] = this.#currentPage();
      queryParams['size'] = this.#pageSize();
    }

    return this.proxy.read(queryParams).pipe(
      tap(records => {
        this.setData(records);
        this.discardChanges();
        this.emit('load', [records]);
      }),
      tap(() => this.setLoading(false)),
      catchError(error => {
        this.setLoading(false);
        this.setError(error);
        this.emit('error', [error]);
        return throwError(() => error);
      }),
      takeUntilDestroyed(this.destroyRef)
    );
  }

  /**
   * Add new record
   */
  add(record: Partial<T>): T {
    const newRecord = { ...record };

    if (this.config.autosync) {
      void this.proxy.create(newRecord as T).pipe(
        tap((result: T | readonly T[]) => {
          if (Array.isArray(result)) {
            this.setData(result as readonly T[]);
          } else {
            this.#dataSignal.update(arr => [...arr, result as T]);
          }
        }),
        catchError(error => {
          this.setError(error);
          return throwError(() => error);
        }),
        takeUntilDestroyed(this.destroyRef)
      ).subscribe();
    } else {
      this.#changes.added.push(newRecord as T);
      this.#dirtySignal.set(true);
    }

    this.emit('add', [newRecord as T]);
    return newRecord as T;
  }

  /**
   * Update existing record (Optimistic)
   */
  update(id: ModelId<T>, changes: Partial<T>): T | null {
    let updated: T | null = null;
    const idField = this.proxy.config.idProperty as keyof T;

    const previousData = [...this.#dataSignal()];

    this.#dataSignal.set(
      this.#dataSignal().map(r => {
        if (r[idField] === id) {
          updated = { ...r, ...changes };
          return updated;
        }
        return r;
      })
    );

    if (updated) {
      if (this.config.autosync) {
        void this.proxy.update(id, updated).pipe(
          catchError(error => {
            console.error(`${this.constructor.name}.update sync error:`, error);
            this.setData(previousData);
            this.emit('error', [error]);
            return throwError(() => error);
          }),
          takeUntilDestroyed(this.destroyRef)
        ).subscribe();
      } else {
        const isAdded = this.#changes.added.some(r => r[idField] === id);
        if (!isAdded) {
          this.#changes.updated.push(updated);
        }
        this.#dirtySignal.set(true);
      }
      this.emit('update', [updated]);
    }

    return updated;
  }

  /**
   * Remove record (Optimistic)
   */
  remove(id: ModelId<T>): boolean {
    const idField = this.proxy.config.idProperty as keyof T;
    const record = this.getById(id);

    const previousData = [...this.#dataSignal()];

    this.#dataSignal.set(this.#dataSignal().filter(r => r[idField] !== id));

    if (record) {
      if (this.config.autosync) {
        void this.proxy.delete(id).pipe(
          tap((result: void | readonly T[]) => {
            if (Array.isArray(result)) {
              this.setData(result as readonly T[]);
            }
          }),
          catchError(error => {
            console.error(`${this.constructor.name}.remove sync error:`, error);
            this.setData(previousData);
            this.emit('error', [error]);
            return throwError(() => error);
          }),
          takeUntilDestroyed(this.destroyRef)
        ).subscribe();
      } else {
        this.#changes.removed.push(record);
        this.#dirtySignal.set(true);
      }
      this.emit('remove', [id]);
    }

    return true;
  }

  /**
   * Sync changes to backend
   */
  sync(): Observable<void> {
    if (!this.dirty()) {
      return of(void 0);
    }

    return this.proxy.sync(this.#changes).pipe(
      tap(() => {
        this.emit('sync', [{ ...this.#changes }]);
        this.clearChanges();
      }),
      catchError(error => {
        this.emit('error', [error]);
        return throwError(() => error);
      }),
      takeUntilDestroyed(this.destroyRef)
    );
  }

  // ── Utility Methods ───────────────────────────────────────

  reset(): void {
    this.#dataSignal.set([]);
    this.clearChanges();
    this.setError(null);
    this.setLoading(false);
    this.setTotal(null);
    this.emit('reset', []);
  }

  discardChanges(): void {
    this.clearChanges();
  }

  getById(id: ModelId<T>): T | undefined {
    const idField = this.proxy.config.idProperty as keyof T;
    return this.#dataSignal().find(r => r[idField] === id);
  }

  find(predicate: (record: T) => boolean): T | undefined {
    return this.#dataSignal().find(predicate);
  }

  getState(): StoreState<T> {
    return {
      name: this.constructor.name,
      count: this.count(),
      total: this.total(),
      dirty: this.dirty(),
      changes: { ...this.#changes },
      data: [...this.#dataSignal()],
      meta: undefined
    };
  }

  logState(): void {
    const state = this.getState();
    console.group(`📦 ${state.name} AfrStore`);
    console.log('Count:', state.count);
    console.log('Total:', state.total);
    console.log('Dirty:', state.dirty);
    console.log('Changes:', state.changes);
    console.log('Data:', state.data);
    console.groupEnd();
  }

  // ── Event System ──────────────────────────────────────────

  on(event: string, callback: (args: readonly unknown[]) => void): void {
    if (!this.#listeners.has(event)) {
      this.#listeners.set(event, new Set());
    }
    this.#listeners.get(event)!.add(callback);
  }

  off(event: string, callback: (args: readonly unknown[]) => void): void {
    this.#listeners.get(event)?.delete(callback);
  }

  protected emit(event: string, args: readonly unknown[]): void {
    this.#listeners.get(event)?.forEach(cb => cb(args));
  }

  // ── Protected Helpers ─────────────────────────────────────

  protected clearChanges(): void {
    this.#changes.added = [];
    this.#changes.updated = [];
    this.#changes.removed = [];
    this.#dirtySignal.set(false);
  }

  protected generateId(): string | number {
    return Date.now();
  }

  protected syncFallback(): Observable<void> {
    const operations: Observable<unknown>[] = [];
    const idField = this.proxy.config.idProperty as keyof T;

    if (this.#changes.added.length) {
      operations.push(...this.#changes.added.map(r =>
        this.proxy.create(r))
      );
    }

    if (this.#changes.updated.length) {
      operations.push(
        ...this.#changes.updated.map(r =>
          this.proxy.update(r[idField] as ModelId<T>, r)
        )
      );
    }

    if (this.#changes.removed.length) {
      operations.push(...this.#changes.removed.map(r =>
        this.proxy.delete(r[idField] as ModelId<T>))
      );
    }

    return operations.length > 0 ? forkJoin(operations).pipe(
      map(() => void 0),
      tap(() => this.clearChanges())
    ) : of(void 0);
  }

  protected setData(data: readonly T[]): void {
    this.#dataSignal.set(data);
    this.setLoading(false);
    this.setError(null);
  }

  protected setLoading(isLoading: boolean): void {
    this.#loadingSignal.set(isLoading);
  }

  protected setError(error: Error | null): void {
    this.#errorSignal.set(error);
  }

  protected setTotal(total: number | null): void {
    this.#totalSignal.set(total);
  }
}
