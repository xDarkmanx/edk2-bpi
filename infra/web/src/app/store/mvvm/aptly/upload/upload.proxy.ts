import { HttpClient, HttpEvent } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { environment } from '@afr/environment';

export interface UploadDir {
  Name: string;
  Files: string[];
}

export interface AddFileReport {
  Added: string[];
  Removed: string[];
  Warnings: string[];
}

export interface AddFileResult {
  FailedFiles: string[] | null;
  Report: AddFileReport;
}

/** Каталог, куда панель складывает свои загрузки. */
export const UPLOAD_DIR = 'webui';

@Injectable({ providedIn: 'root' })
export class UploadProxy {
  private readonly http = inject(HttpClient);

  dirs(): Observable<string[]> {
    return this.http.get<string[]>(`${environment.api}/files`);
  }

  listDir(dir: string): Observable<string[]> {
    return this.http.get<string[]>(`${environment.api}/files/${encodeURIComponent(dir)}`);
  }

  upload(file: File): Observable<HttpEvent<unknown>> {
    const body = new FormData();
    body.append('file', file, file.name);
    return this.http.post(`${environment.api}/files/${UPLOAD_DIR}`, body, {
      reportProgress: true,
      observe: 'events'
    });
  }

  /** HTTP всегда 200: провал виден по FailedFiles в теле. */
  addFile(repo: string, dir: string, file: string): Observable<AddFileResult> {
    return this.http.post<AddFileResult>(
      `${environment.api}/repos/${encodeURIComponent(repo)}/file/${encodeURIComponent(dir)}/${encodeURIComponent(file)}`,
      {}
    );
  }

  removeFile(dir: string, file: string): Observable<void> {
    return this.http.delete<void>(
      `${environment.api}/files/${encodeURIComponent(dir)}/${encodeURIComponent(file)}`
    );
  }
}
