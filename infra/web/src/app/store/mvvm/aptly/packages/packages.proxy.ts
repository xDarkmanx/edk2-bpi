import { HttpClient } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { environment } from '@afr/environment';

@Injectable({ providedIn: 'root' })
export class PackagesProxy {
  private readonly http = inject(HttpClient);

  list(repo: string): Observable<string[]> {
    return this.http.get<string[]>(
      `${environment.api}/repos/${encodeURIComponent(repo)}/packages`
    );
  }

  remove(repo: string, refs: string[]): Observable<string[]> {
    return this.http.delete<string[]>(
      `${environment.api}/repos/${encodeURIComponent(repo)}/packages`,
      { body: { PackageRefs: refs } }
    );
  }
}
