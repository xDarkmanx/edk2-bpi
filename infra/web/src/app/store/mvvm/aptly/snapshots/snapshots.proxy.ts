import { HttpClient } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { environment } from '@afr/environment';

import { Snapshot } from './snapshots.model';

@Injectable({ providedIn: 'root' })
export class SnapshotsProxy {
  private readonly http = inject(HttpClient);
  private readonly base = `${environment.api}/snapshots`;

  list(): Observable<Snapshot[]> {
    return this.http.get<Snapshot[]>(this.base);
  }

  createFromRepo(repo: string, name: string, description: string): Observable<Snapshot> {
    return this.http.post<Snapshot>(
      `${environment.api}/repos/${encodeURIComponent(repo)}/snapshots`,
      { Name: name, Description: description }
    );
  }

  remove(name: string): Observable<void> {
    return this.http.delete<void>(`${this.base}/${encodeURIComponent(name)}`);
  }
}
