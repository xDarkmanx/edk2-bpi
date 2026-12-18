export interface Snapshot {
  Name: string;
  Description: string;
  CreatedAt: string;
  SourceKind: string;
  Sources: { Component?: string; Name: string }[];
  /** Индексная сигнатура — требование AfrDataTable/DataRow. */
  [key: string]: unknown;
}
