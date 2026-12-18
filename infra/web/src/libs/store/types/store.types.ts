// types/store.types.ts
import { Observable } from 'rxjs';

import {
  BaseModel,
  WsBaseModel,
  MetaData
} from '@afr/common';

/**
 * Ws Mode config
 */
export type WsMode = 'ws' | 'socketio';

/**
 * Ws Connection State
 */
export type WsConnState = 'idle' | 'connecting' | 'connected' | 'disconnected' | 'error';

/**
 * Proxy operations (for event typing)
 */
export type ProxyOperation = 'read' | 'create' | 'update' | 'delete' | 'sync';

/**
 * Extracts ID type from model
 * Example: ModelId<Project> → number
 */
export type ModelId<T extends BaseModel> = T[keyof T & string] & (string | number);

/**
 * Extracts ID field name from model
 * Example: ModelIdField<Project> → 'cp_id' | 'id' | etc.
 */
export type ModelIdField<T extends BaseModel> = keyof T & string;

/**
 * Base Proxy configuration
 */
export interface ProxyConfigBase<IDFieldName extends string = 'id'> {
  readonly idProperty?: IDFieldName;
  readonly dataKey?: string;
  readonly debug?: boolean;
}

/**
 * Configuration for storage proxy
 * @remarks
 * - `type`: defaults to `'local'` if not provided
 * - `debug`: defaults to `false` if not provided
 */
export interface StorageProxyConfig {
  readonly type?: 'session' | 'local';
  readonly debug?: boolean;
}

/**
 * API Proxy configuration (HTTP)
 */
export interface ApiProxyConfig<IDFieldName extends string = 'id'> extends ProxyConfigBase<IDFieldName> {
  readonly apiUrl: string;
  readonly successKey?: string;
  readonly totalKey?: string;
}

/**
 * File Proxy configuration (JSON file)
 */
export interface FileProxyConfig<IDFieldName extends string = 'id'> extends ProxyConfigBase<IDFieldName> {
  readonly filePath: string;
}


/**
 * Query parameters for API requests
 */
export interface QueryParams {
  [key: string]: string | number | boolean | null;
}

/**
 * Changes tracking for synchronization (sync tracking)
 * Backend may need full records for delete operations (e.g., DNS Dynamic Zone Update)
 */
export interface StoreChanges<T extends BaseModel> {
  readonly added: readonly T[];
  readonly updated: readonly T[];
  readonly removed: readonly T[];
}

/**
 * Mutable version of StoreChanges (for internal use)
 */
export interface MutableStoreChanges<T extends BaseModel> {
  added: T[];
  updated: T[];
  removed: T[];
}

// store.types.ts

export interface StoreFeatureConfig {
  readonly autoload?: boolean;
  readonly autosync?: boolean;

  readonly search?: boolean;
  readonly searchMode?: 'local' | 'remote';

  readonly pagination?: boolean;
  readonly paginationMode?: 'local' | 'remote';
  readonly pageSize?: number;
}

/**
 * Base Proxy contract - all proxies must implement this
 */
export interface IProxy<T extends BaseModel> {
  readonly config: ProxyConfigBase<ModelIdField<T>>;
  read(params?: QueryParams): Observable<readonly T[]>;
  create(record: Partial<T>): Observable<T | readonly T[]>;
  update(id: ModelId<T>, record: T): Observable<T>;
  delete(id: ModelId<T>): Observable<void | readonly T[]>;
  sync(changes: StoreChanges<T>): Observable<void>;
}

/**
 * Storage Proxy contract - all stoage proxies must implement this
 */
export interface IStorageProxy {
  readonly config: StorageProxyConfig;
  resolveKey(fieldName: string): string;
  read<T>(key: string): Observable<T | null>;
  write<T>(key: string, value: T): Observable<void>;
  remove(key: string): Observable<void>;
  has(key: string): Observable<boolean>;
  clear(): Observable<void>;
}

/**
 * API Proxy contract (extends IProxy with HTTP-specific methods)
 */
export interface IApiProxy<T extends BaseModel> extends IProxy<T> {
  readonly config: ApiProxyConfig<ModelIdField<T>>;
}

/**
 * File Proxy contract (extends IProxy with file-specific methods)
 */
export interface IFileProxy<T extends BaseModel> extends IProxy<T> {
  readonly config: FileProxyConfig<ModelIdField<T>>;
  clearCache(): void;
  hasCache(): boolean;
}

/**
 * WebSocket Proxy configuration
 * @remarks All fields are readonly — config is immutable after creation
 */
export interface WsProxyConfig {
  readonly mode: WsMode;
  readonly url: string;
  readonly namespace?: string | undefined;
  readonly path?: string | undefined;
  readonly transports?: ('websocket' | 'polling')[];
  readonly eventKey?: string;
  readonly autoConnect?: boolean;
  readonly reconnect?: {
    readonly attempts: number;
    readonly delay: number
  };
  readonly debug?: boolean;
}

/**
 * WebSocket Store state (internal mutable structure)
 * @remarks This is updated via signal.update() — do NOT add readonly here.
 *          External immutability is guaranteed by Signal.asReadonly().
 */
export interface WsState<T extends MetaData> {
  connection: WsConnState;
  lastEvent: keyof T | null;
  lastPayload: T[keyof T] | null;
  error: Error | null;
  subscribedEvents: (keyof T)[];
}

/**
 * WebSocket Message envelope
 * Generic T is the payload data type
 * K is the key name for the event (e.g., 'event', 'channel')
 */
export type WsMessage<T = unknown, EventKey extends string = 'event'> = WsBaseModel<EventKey> & {
  readonly data: T;
};

/**
 * Store state (for debug / logState)
 */
export interface StoreState<T extends BaseModel> {
  readonly name: string;
  readonly count: number;
  readonly total?: number | null;
  readonly dirty: boolean;
  readonly changes: StoreChanges<T>;
  readonly data: readonly T[];
  readonly meta?: MetaData;
}

/**
 * Base API response type
 */
export interface ApiResponse<T> {
  readonly success: boolean;
  readonly data: T;
  readonly total?: number | null;
}
