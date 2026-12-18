import {inject, Injectable} from "@angular/core";
import { HttpClient, HttpHeaders } from "@angular/common/http";

import { Observable } from "rxjs";

import { DaDataType } from "../enums/dadata.enum";
import {
  DaDataConfig,
  DaDataResponse
} from "../models/dadata.models";

@Injectable({
  providedIn: 'root'
})
export class DaDataService {
  http: HttpClient = inject(HttpClient)
  apiKey = '';

  setApiKey(key: string) {
    this.apiKey = key;
  }

  getData(
    value: string,
    type: DaDataType = DaDataType.address,
    config: DaDataConfig
  ): Observable<DaDataResponse> {
    const httpOptions = {
      headers: new HttpHeaders({
        Accept: 'application/json',
        'Content-Type': 'application/json',
        Authorization: 'Token ' + this.apiKey,
      })
    };

    const body = Object.assign(
      {},
      { query: value },
      { count: config?.limit },
      { location: config?.locations },
      { location_boost: config?.locationsBoost },
      { from_bound: config?.bounds?.fromBound },
      { to_bound: config?.bounds?.toBound }
    );

    return this.http.post<DaDataResponse>('https://suggestions.dadata.ru/suggestions/api/4_1/rs/suggest/' + type, body, httpOptions);
  }
}
