import { HttpClient } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { environment } from '@afr/environment';

export interface AuditEntry {
  id: number;
  login: string;
  method: string;
  path: string;
  status: number;
  created_at: string;
}

@Injectable({ providedIn: 'root' })
export class AuditProxy {
  private readonly http = inject(HttpClient);

  list(limit = 1000): Observable<AuditEntry[]> {
    return this.http.get<AuditEntry[]>(`${environment.api}/auth/audit`, {
      params: { limit: String(limit) }
    });
  }
}
