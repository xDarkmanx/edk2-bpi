// index.ts
// Types
export type {
  ApiResponse,
  ModelId,
  ModelIdField,
  ProxyConfigBase,

  ApiProxyConfig,
  StorageProxyConfig,
  FileProxyConfig,
  QueryParams,
  StoreChanges,
  MutableStoreChanges,

  StoreFeatureConfig,

  IProxy,
  IStorageProxy,
  IApiProxy,
  IFileProxy,

  ProxyOperation,
  StoreState,

  WsMode,
  WsState,
  WsConnState,
  WsMessage,
  WsProxyConfig
} from './types/store.types';

// Proxies
// Api
export { AfrApiProxy } from './proxy/api-proxy';

// File
export { AfrFileProxy } from './proxy/file-proxy';

// (Session|Local) Storage
export { AfrStorageProxy } from './proxy/storage-proxy';

// Websocket
export { AfrWsProxy } from './proxy/ws-proxy';

// Core
// Api etc...
export { AfrStore } from './core/store';

// (Session|Local)
export { AfrStorageStore } from './core/storage-store';

// Websocket
export { AfrWsStore } from './core/ws-store';
