export interface AptlyRepo {
  Name: string;
  Comment: string;
  DefaultDistribution: string;
  DefaultComponent: string;
  /** Индексная сигнатура — требование AfrDataTable/DataRow. */
  [key: string]: unknown;
}

export interface AptlyRepoCreate {
  Name: string;
  Comment: string;
  DefaultDistribution: string;
  DefaultComponent: string;
}
