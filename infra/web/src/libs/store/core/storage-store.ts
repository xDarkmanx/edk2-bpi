// core/storage-store.ts
import { Injectable, inject, DestroyRef, signal, Signal, effect, WritableSignal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { catchError, Observable, throwError } from 'rxjs';

import { IStorageProxy, StorageProxyConfig } from '../types/store.types';
import { MetaData } from '@afr/common';

/**
 * Abstract base class for reactive browser storage management.
 * Provides signal-based access to key-value storage with auto-sync.
 *
 * Does not extend AfrStore — this is key-value, not a CRUD collection.
 *
 * @template M — State Model interface (defines structure of stored data, e.g. AppState)
 * @template P — Concrete storage proxy implementation (must extend IStorageProxy)
 *
 * @example
 * ```typescript
 * export interface AppState {
 *   theme: 'light' | 'dark';
 *   projectId: number | null;
 * }
 *
 * @Injectable({ providedIn: 'root' })
 * export class AppStateStore extends AfrStorageStore<AppState, AppStorageProxy> {
 *   constructor(proxy: AppStorageProxy) {
 *     super(proxy);
 *   }
 *
 *   readonly theme = this.signal('theme', 'light');
 *   readonly projectId = this.signal('projectId', null);
 * }
 * ```
 */
@Injectable()
export abstract class AfrStorageStore<M extends MetaData, P extends IStorageProxy> {
  protected readonly proxy: P;
  private readonly destroyRef = inject(DestroyRef);

  readonly #signals = new Map<string, WritableSignal<unknown>>();

  readonly #loading = signal(false);
  readonly loading = this.#loading.asReadonly();

  readonly #error = signal<Error | null>(null);
  readonly error = this.#error.asReadonly();

  constructor(proxy: P) {
    this.proxy = proxy;
  }

  signal<K extends keyof M>(key: K, defaultValue: M[K]): Signal<M[K]> {
    const fieldName = key as string;
    const storageKey = this.proxy.resolveKey(fieldName);

    const existing = this.#signals.get(storageKey);
    if (existing) return existing.asReadonly() as Signal<M[K]>;

    const writableSig = signal<M[K]>(defaultValue);
    let isInitialized = false;

    this.proxy.read<M[K]>(storageKey).pipe(
      takeUntilDestroyed(this.destroyRef),
      catchError(err => {
        console.warn(`Failed to load '${fieldName}':`, err);
        return throwError(() => err);
      })
    ).subscribe({
      next: (value) => {
        if (value !== null) {
          writableSig.set(value)
        };
        isInitialized = true;
      }
    });

    effect(() => {
      const value = writableSig();

      if (!isInitialized) return;

      if (!this.#isEqual(value, defaultValue)) {
        this.proxy.write(storageKey, value).pipe(
          takeUntilDestroyed(this.destroyRef),
          catchError(err => {
            console.error(`Failed to save '${fieldName}':`, err);
            return throwError(() => err);
          })
        ).subscribe();
      }
    });

    this.#signals.set(storageKey, writableSig);

    return writableSig.asReadonly();
  }

  set<K extends keyof M>(key: K, value: M[K]): Observable<void> {
    const storageKey = this.proxy.resolveKey(key as string);
    const sig = this.#signals.get(storageKey) as WritableSignal<M[K]> | undefined;

    if (sig) {
      sig.set(value);
    }

    return this.proxy.write(storageKey, value);
  }

  remove<K extends keyof M>(key: K, defaultValue?: M[K]): Observable<void> {
    const storageKey = this.proxy.resolveKey(key as string);
    const sig = this.#signals.get(storageKey) as WritableSignal<M[K]> | undefined;

    if (sig && defaultValue !== undefined) {
      sig.set(defaultValue);
    }

    return this.proxy.remove(storageKey);
  }

  clear(): Observable<void> {
    this.#signals.forEach(sig => {
      (sig as WritableSignal<unknown>).set(null);
    });
    this.#signals.clear();

    return this.proxy.clear().pipe(
      catchError(err => {
        this.#error.set(err);
        return throwError(() => err);
      })
    );
  }

  /**
   * Check if key exists in storage.
   */
  has(key: string): Observable<boolean> {
    const storageKey = this.proxy.resolveKey(key as string);

    return this.proxy.has(storageKey).pipe(
      catchError(err => {
        this.#error.set(err);
        return throwError(() => err);
      })
    );
  }

  /**
   * Get all keys in storage (for debugging).
   */
  keys(): string[] {
    const storage = this.proxy.config.type === 'session' ? sessionStorage : localStorage;
    return Object.keys(storage);
  }

  /**
   * Get current store debug info.
   */
  getState(): {
    storageType: StorageProxyConfig['type'];
    keys: string[];
    cachedSignals: number;
    loading: boolean;
    error: Error | null;
  } {
    return {
      storageType: this.proxy.config.type,
      keys: this.keys(),
      cachedSignals: this.#signals.size,
      loading: this.loading(),
      error: this.error()
    };
  }

  /**
   * Log store state to console (for debugging).
   */
  logState(): void {
    const state = this.getState();
    console.group(`📦 ${this.constructor.name} AfrStorageStore`);
    console.log('Storage Type:', state.storageType);
    console.log('Keys:', state.keys);
    console.log('Cached Signals:', state.cachedSignals);
    console.log('Loading:', state.loading);
    console.log('Error:', state.error);
    console.groupEnd();
  }

  /**
   * Deep equality check to avoid unnecessary writes.
   */
  #isEqual<T>(a: T, b: T): boolean {
    if (a === b) return true;
    if (typeof a !== 'object' || a === null) return false;
    return JSON.stringify(a) === JSON.stringify(b);
  }
}
