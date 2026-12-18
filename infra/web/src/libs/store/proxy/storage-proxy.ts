// proxy/storage-proxy.ts
import { Injectable } from '@angular/core';
import { Observable, of, throwError } from 'rxjs';

import {
  IStorageProxy,
  StorageProxyConfig
} from '../types/store.types';

@Injectable()
export abstract class AfrStorageProxy<K> implements IStorageProxy {
  protected readonly storage: Storage;
  readonly config: Required<StorageProxyConfig>;

  constructor(config: StorageProxyConfig) {
    this.config = {
      type: 'local',
      debug: false,
      ...config
    } as Required<StorageProxyConfig>;

    this.storage = this.config.type === 'session' ? window.sessionStorage : window.localStorage;
  }

  resolveKey(fieldName: keyof K & string): string {
    return fieldName;
  }

  read<T>(key: string): Observable<T | null> {
    try {
      const raw = this.storage.getItem(key);
      if (!raw) return of(null);
      const parsed = JSON.parse(raw) as T;
      return of(parsed);
    } catch (error) {
      if (this.config.debug) {
        console.error(`❌ StorageProxy.read('${key}') error:`, error);
      }

      return throwError(() => error);
    }
  }

  write<T>(key: string, value: T): Observable<void> {
    try {
      this.storage.setItem(key, JSON.stringify(value));
      return of(void 0);
    } catch (error) {
      if (this.config.debug) {
        console.error(`❌ StorageProxy.write('${key}') error:`, error);
      }
      return throwError(() => error);
    }
  }

  remove(key: string): Observable<void> {
    try {
      this.storage.removeItem(key);
      return of(void 0);
    } catch (error) {
      if (this.config.debug) {
        console.error(`❌ StorageProxy.remove('${key}') error:`, error);
      }
      return throwError(() => error);
    }
  }

  has(key: string): Observable<boolean> {
    try {
      return of(this.storage.getItem(key) !== null);
    } catch (error) {
      if (this.config.debug) {
        console.error(`❌ StorageProxy.has('${key}') error:`, error);
      }
      return throwError(() => error);
    }
  }

  clear(): Observable<void> {
    try {
      this.storage.clear();
      return of(void 0);
    } catch (error) {
      if (this.config.debug) {
        console.error('❌ StorageProxy.clear() error:', error);
      }
      return throwError(() => error);
    }
  }
}
