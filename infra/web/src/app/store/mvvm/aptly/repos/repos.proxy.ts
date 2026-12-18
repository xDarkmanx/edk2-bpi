import { HttpClient } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { environment } from '@afr/environment';

import { AptlyRepo, AptlyRepoCreate } from './repos.model';

/**
 * aptly отдаёт голые JSON-массивы без обёртки {data,total} —
 * поэтому bespoke-прокси вместо AfrApiProxy.
 */
@Injectable({ providedIn: 'root' })
export class ReposProxy {
  private readonly http = inject(HttpClient);
  private readonly base = `${environment.api}/repos`;

  list(): Observable<AptlyRepo[]> {
    return this.http.get<AptlyRepo[]>(this.base);
  }

  create(repo: AptlyRepoCreate): Observable<AptlyRepo> {
    return this.http.post<AptlyRepo>(this.base, repo);
  }

  remove(name: string): Observable<void> {
    return this.http.delete<void>(`${this.base}/${encodeURIComponent(name)}`);
  }
}
