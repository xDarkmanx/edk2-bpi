// proxy/file-proxy.ts
import { Injectable } from '@angular/core';
import { Observable, throwError, of } from 'rxjs';

import { BaseModel } from '@afr/common';

import {
  ModelId,
  ModelIdField,
  QueryParams,
  IProxy,
  FileProxyConfig,
  StoreChanges
} from '../types/store.types';

/**
 * AfrFileProxy — Reads data from a file (JSON, XML, CSV, or custom format)
 *
 * Note: File operations are read-only (create/update/delete/sync throw errors)
 *
 * @template T — Model type
 *
 * @example
 * ```typescript
 * export class CountryFileProxy extends AfrFileProxy<Country> {
 *   constructor() {
 *     super({
 *       filePath: '/data/countries.json',
 *       dataKey: 'data',
 *       idProperty: 'id'
 *     });
 *   }
 * }
 * ```
 */
@Injectable()
export abstract class AfrFileProxy<T extends BaseModel> implements IProxy<T> {
  readonly config: Required<FileProxyConfig<ModelIdField<T>>>;
  #cachedData: readonly T[] | null = null;

  constructor(config: FileProxyConfig<ModelIdField<T>>) {
    this.config = {
      idProperty: 'id' as ModelIdField<T>,
      dataKey: 'data',
      debug: false,
      ...config
    } as Required<FileProxyConfig<ModelIdField<T>>>;
  }

  /**
   * Read data from file
   *
   * @param _params — Ignored (can add filtering later if needed)
   * @returns Observable with array of records
   */
  read(_params?: QueryParams): Observable<readonly T[]> {
    // Return cached data if available
    if (this.#cachedData) {
      return of(this.#cachedData);
    }

    // Read file via fetch
    return new Observable<readonly T[]>(observer => {
      fetch(this.config.filePath)
        .then(response => {
          if (!response.ok) {
            throw new Error(`Failed to load ${this.config.filePath}: ${response.status}`);
          }
          return response.text(); // Changed to text() for format flexibility
        })
        .then(dataText => {
          let records: readonly T[];
          let parsedData: unknown;

          // Parse based on format (default: JSON)
          try {
            parsedData = JSON.parse(dataText);
          } catch (error) {
            // Preserve original error with cause
            throw new Error(`Failed to parse ${this.config.filePath}`, { cause: error });
          }

          // Extract records based on dataKey
          if (this.config.dataKey && typeof parsedData === 'object' && parsedData !== null) {
            const extracted = (parsedData as { [key: string]: unknown })[this.config.dataKey];
            if (Array.isArray(extracted)) {
              records = extracted as readonly T[];
            } else {
              throw new Error(`dataKey '${this.config.dataKey}' not found in ${this.config.filePath}`);
            }
          } else if (Array.isArray(parsedData)) {
            records = parsedData as readonly T[];
          } else {
            throw new Error(`Invalid data format in ${this.config.filePath}`);
          }

          this.#cachedData = records;
          observer.next(records);
          observer.complete();
        })
        .catch(error => {
          observer.error(error);
        });
    });
  }

  /**
   * Create — Not supported (file is read-only)
   */
  create(_record: Partial<T>): Observable<T> {
    return throwError(() => new Error(
      `AfrFileProxy does not support 'create' — ${this.config.filePath} is read-only`
    ));
  }

  /**
   * Update — Not supported (file is read-only)
   */
  update(_id: ModelId<T>, _record: Partial<T>): Observable<T> {
    return throwError(() => new Error(
      `AfrFileProxy does not support 'update' — ${this.config.filePath} is read-only`
    ));
  }

  /**
   * Delete — Not supported (file is read-only)
   */
  delete(_id: ModelId<T>): Observable<void> {
    return throwError(() => new Error(
      `AfrFileProxy does not support 'delete' — ${this.config.filePath} is read-only`
    ));
  }

  /**
   * Sync — Not supported (file is read-only)
   */
  sync(_changes: StoreChanges<T>): Observable<void> {
    return throwError(() => new Error(
      `AfrFileProxy does not support 'sync' — ${this.config.filePath} is read-only`
    ));
  }

  /**
   * Clear cache (to re-read file)
   */
  clearCache(): void {
    this.#cachedData = null;
  }

  /**
   * Check if cache exists
   */
  hasCache(): boolean {
    return this.#cachedData !== null;
  }
}
