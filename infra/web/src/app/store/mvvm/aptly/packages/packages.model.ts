export interface PackageRow {
  /** Полная ссылка-ключ aptly (для /api/packages/:key и операций). */
  ref: string;
  ptype: 'binary' | 'source';
  arch: string;
  name: string;
  version: string;
  /** Индексная сигнатура — требование AfrDataTable/DataRow. */
  [key: string]: unknown;
}
