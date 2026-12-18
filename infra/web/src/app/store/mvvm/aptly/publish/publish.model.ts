export interface PublishSource {
  Component?: string;
  Name: string;
}

export interface PublishEndpoint {
  Storage: string;
  Prefix: string;
  Distribution: string;
  SourceKind: string;
  Sources: PublishSource[];
  Architectures: string[];
  /** Индексная сигнатура — требование AfrDataTable/DataRow. */
  [key: string]: unknown;
}

/**
 * aptly адресует публикации как /publish/:prefix/:distribution,
 * но корневой префикс "." в URL задавался бы как "." и съедался роутером.
 * Трюк из исходников: "storage:prefix" — ":." парсится в storage="", prefix=".".
 */
export function prefixParam(prefix: string): string {
  return prefix === '.' || prefix === '' ? ':.' : prefix;
}
