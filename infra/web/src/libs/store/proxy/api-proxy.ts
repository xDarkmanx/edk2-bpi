// proxy/api-proxy.ts
import { Injectable, inject } from '@angular/core';
import { HttpClient, HttpParams } from '@angular/common/http';
import { Observable, throwError } from 'rxjs';
import { map, catchError } from 'rxjs/operators';

import { BaseModel } from '@afr/common';

import {
  ModelId,
  ModelIdField,
  ApiProxyConfig,
  QueryParams,
  IProxy,
  StoreChanges
} from '../types/store.types';

/**
 * AfrApiProxy — Base class for HTTP API proxies
 *
 * Provides default CRUD operations with flexible response parsing
 * All methods can be overridden for custom behavior
 *
 * @template T — Model type (must extend BaseModel)
 *
 * @example
 * ```typescript
 * export class CountryApiProxy extends AfrApiProxy<Country> {
 *   constructor() {
 *     super({
 *       apiUrl: '/api/v2/countries',
 *       dataKey: 'data',
 *       idProperty: 'id'
 *     });
 *   }
 * }
 * ```
 */
@Injectable()
export abstract class AfrApiProxy<T extends BaseModel> implements IProxy<T> {
  protected readonly http = inject(HttpClient);

  /**
   * Configuration with default values
   */
  readonly config: Required<ApiProxyConfig<ModelIdField<T>>>;

  constructor(config: ApiProxyConfig<ModelIdField<T>>) {
    this.config = {
      idProperty: 'id' as ModelIdField<T>,
      dataKey: 'data',
      successKey: 'success',
      totalKey: 'total',
      debug: false,
      ...config
    } as Required<ApiProxyConfig<ModelIdField<T>>>;
  }

  /**
   * Read data from API
   *
   * @param params — Query parameters (optional)
   * @returns Observable with array of records
   */
  read(params?: QueryParams): Observable<readonly T[]> {
    return this.defaultRead(params);
  }

  /**
   * Create new record
   *
   * @param record — Partial record data
   * @returns Observable with created record
   */
  create(record: Partial<T>): Observable<T | readonly T[]> {
    return this.defaultCreate(record);
  }

  /**
   * Update existing record
   *
   * @param id — Record ID
   * @param record — Partial record data
   * @returns Observable with updated record
   */
  update(id: ModelId<T>, record: T): Observable<T> {
    return this.defaultUpdate(id, record);
  }

  /**
   * Delete record
   *
   * @param id — Record ID
   * @returns Observable with void
   */
  delete(id: ModelId<T>): Observable<void | readonly T[]> {
    return this.defaultDelete(id);
  }

  /**
   * Sync changes to backend
   *
   * @param changes — Added, updated, and removed records
   * @returns Observable with void
   * Note: Backend handles batch processing of changes
   */
  sync(changes: StoreChanges<T>): Observable<void> {
    return this.defaultSync(changes);
  }

  /**
   * Default GET request with flexible response parsing
   *
   * @param params — Query parameters
   * @returns Observable with array of records
   */
  protected defaultRead(params?: QueryParams): Observable<readonly T[]> {
    let httpParams = new HttpParams();
    if (params) {
      Object.entries(params).forEach(([key, value]) => {
        if (value != null) {
          httpParams = httpParams.set(key, String(value));
        }
      });
    }

    return this.http.get<unknown>(`${this.config.apiUrl}`, { params: httpParams }).pipe(
      map(response => this.#parseReadResponse(response)),
      catchError(error => {
        if (this.config.debug) {
          console.error(`❌ ${this.constructor.name}.read error:`, error);
        }
        return throwError(() => error);
      })
    );
  }

  /**
   * Default POST request for create
   *
   * @param record — Record data
   * @returns Observable with created record
   */
  protected defaultCreate(record: Partial<T>): Observable<T> {
    return this.http.post<T>(`${this.config.apiUrl}`, record).pipe(
      map(response => this.#parseItemResponse(response)),
      catchError(error => {
        if (this.config.debug) {
          console.error(`❌ ${this.constructor.name}.create error:`, error);
        }
        return throwError(() => error);
      })
    );
  }

  /**
   * Default PUT request for update
   *
   * @param record — Record data
   * @returns Observable with updated record
   */
  protected defaultUpdate(id: ModelId<T>, record: T): Observable<T> {
    return this.http.put<T>(`${this.config.apiUrl}/${encodeURIComponent(String(id))}`, record).pipe(
      map(response => this.#parseItemResponse(response)),
      catchError(error => {
        if (this.config.debug) {
          console.error(`❌ ${this.constructor.name}.update error:`, error);
        }
        return throwError(() => error);
      })
    );
  }

  /**
   * Default DELETE request
   *
   * @param id — Record ID
   * @returns Observable with void
   */
  protected defaultDelete(id: ModelId<T>): Observable<void> {
    return this.http.delete<void>(`${this.config.apiUrl}/${id}`).pipe(
      catchError(error => {
        if (this.config.debug) {
          console.error(`❌ ${this.constructor.name}.delete error:`, error);
        }
        return throwError(() => error);
      })
    );
  }

  /**
   * Default PATCH request for sync
   *
   * @param changes — Added, updated, and removed records
   * @returns Observable with void
   */
  protected defaultSync(changes: StoreChanges<T>): Observable<void> {
    return this.http.patch<void>(`${this.config.apiUrl}`, changes).pipe(
      catchError(error => {
        if (this.config.debug) {
          console.error(`❌ ${this.constructor.name}.sync error:`, error);
        }
        return throwError(() => error);
      })
    );
  }

  /**
   * Extract success flag from response
   *
   * @param response — API response
   * @returns True if success, false otherwise
   * Note: Returns true by default if successKey not found
   */
  protected extractSuccess(response: unknown): boolean {
    if (typeof response === 'object' && response !== null) {
      const obj = response as { [key: string]: unknown };
      if (this.config.successKey && typeof obj[this.config.successKey] === 'boolean') {
        return obj[this.config.successKey] as boolean;
      }
    }
    return true; // Default: success if no HTTP error
  }

  /**
   * Extract total count from response
   *
   * @param response — API response
   * @returns Total count or undefined
   */
  protected extractTotal(response: unknown): number | undefined {
    if (typeof response === 'object' && response !== null) {
      const obj = response as { [key: string]: unknown };
      if (this.config.totalKey && typeof obj[this.config.totalKey] === 'number') {
        return obj[this.config.totalKey] as number;
      }
    }
    return undefined;
  }

  /**
   * Extract data array from response
   *
   * Supports:
   * - Direct array: [...]
   * - Object with dataKey: { data: [...] }
   *
   * @param response — API response
   * @returns Array of records (empty if not found)
   */
  protected extractData(response: unknown): readonly T[] {
    if (Array.isArray(response)) {
      return response as readonly T[];
    }

    if (typeof response === 'object' && response !== null) {
      const obj = response as { [key: string]: unknown };
      if (this.config.dataKey && Array.isArray(obj[this.config.dataKey])) {
        return obj[this.config.dataKey] as readonly T[];
      }
    }

    if (this.config.debug) {
      console.warn(`⚠️ ${this.constructor.name}: Unable to extract data array, returning empty`);
    }
    return [];
  }

  /**
   * Extract single item from response
   *
   * Supports:
   * - Direct object: { id: 1, name: '...' }
   * - Object with dataKey: { data: { id: 1, ... } }
   *
   * @param response — API response
   * @returns Record or null
   */
  protected extractItem(response: unknown): T | null {
    if (typeof response === 'object' && response !== null && !Array.isArray(response)) {
      const obj = response as { [key: string]: unknown };

      // Check dataKey first
      if (this.config.dataKey && typeof obj[this.config.dataKey] === 'object' && obj[this.config.dataKey] !== null) {
        return obj[this.config.dataKey] as T;
      }

      // Check if response itself looks like a record
      if (this.config.idProperty && obj[this.config.idProperty] !== undefined) {
        return response as T;
      }
    }

    if (this.config.debug) {
      console.warn(`⚠️ ${this.constructor.name}: Unable to extract item, returning null`);
    }
    return null;
  }

  /**
   * Composite parser for read() responses
   *
   * @param response — API response
   * @returns Array of records
   */
  #parseReadResponse(response: unknown): readonly T[] {
    const data = this.extractData(response);
    const success = this.extractSuccess(response);
    const total = this.extractTotal(response);

    if (this.config.debug) {
      console.log('📡 API Response:', {
        success: success,
        total: total ?? data.length,
        count: data.length,
        config: {
          dataKey: this.config.dataKey,
          successKey: this.config.successKey,
          totalKey: this.config.totalKey
        }
      });
    }

    if (!success) {
      if (this.config.debug) {
        console.warn(`⚠️ ${this.constructor.name}: API returned success: false, but continuing...`);
      }
    }

    return data;
  }

  /**
   * Composite parser for create/update responses
   *
   * @param response — API response
   * @returns Single record
   */
  #parseItemResponse(response: unknown): T {
    const item = this.extractItem(response);
    const success = this.extractSuccess(response);

    if (!success) {
      if (this.config.debug) {
        console.warn(`⚠️ ${this.constructor.name}: API returned success: false`);
      }
    }

    if (!item) {
      throw new Error(`${this.constructor.name}: Unable to parse response as item`);
    }

    return item;
  }
}
