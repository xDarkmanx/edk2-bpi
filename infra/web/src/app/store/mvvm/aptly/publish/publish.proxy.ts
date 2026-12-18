import { HttpClient } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { environment } from '@afr/environment';

import { PublishEndpoint, prefixParam } from './publish.model';

/** Наш контекст — публикация без GPG-подписи по умолчанию (consumers на [trusted=yes]). */
const skipSigning = { Skip: true };

/** С ключами в keyring aptly — подпись дефолтным секретным ключом. */
const doSign = {};

@Injectable({ providedIn: 'root' })
export class PublishProxy {
  private readonly http = inject(HttpClient);
  private readonly base = `${environment.api}/publish`;

  list(): Observable<PublishEndpoint[]> {
    return this.http.get<PublishEndpoint[]>(this.base);
  }

  /** Опубликовать снапшот в новый (или перезаписать) endpoint. */
  publishSnapshot(snapshot: string, distribution: string, component: string, architectures: string[], sign: boolean): Observable<PublishEndpoint> {
    return this.http.post<PublishEndpoint>(`${this.base}/:.`, {
      SourceKind: 'snapshot',
      Distribution: distribution,
      Architectures: architectures,
      Sources: [{ Component: component, Name: snapshot }],
      ForceOverwrite: true,
      Signing: sign ? doSign : skipSigning
    });
  }

  /** Обновить содержимое endpoint из текущего источника. */
  update(prefix: string, distribution: string): Observable<PublishEndpoint> {
    return this.http.put<PublishEndpoint>(
      `${this.base}/${encodeURIComponent(prefixParam(prefix))}/${encodeURIComponent(distribution)}`,
      { ForceOverwrite: true, Signing: skipSigning }
    );
  }

  /** Переключить endpoint на другой снапшот (только для SourceKind=snapshot). */
  switch(prefix: string, distribution: string, snapshot: string, component: string): Observable<PublishEndpoint> {
    return this.http.put<PublishEndpoint>(
      `${this.base}/${encodeURIComponent(prefixParam(prefix))}/${encodeURIComponent(distribution)}`,
      { ForceOverwrite: true, Snapshots: [{ Component: component, Name: snapshot }], Signing: skipSigning }
    );
  }

  drop(prefix: string, distribution: string): Observable<void> {
    return this.http.delete<void>(
      `${this.base}/${encodeURIComponent(prefixParam(prefix))}/${encodeURIComponent(distribution)}`
    );
  }
}
