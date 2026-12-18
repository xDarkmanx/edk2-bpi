// core/ws-store.ts
import { Injectable, DestroyRef, inject, signal, Signal, computed, effect } from '@angular/core';
import { Observable, tap } from 'rxjs';

import { MetaData } from '@afr/common';
import { AfrWsProxy } from '../proxy/ws-proxy';

import {
  WsConnState,
  WsState
} from '../types/store.types';

@Injectable()
export abstract class AfrWsStore<
  T extends MetaData,
  P extends AfrWsProxy<T, string>
> {
  protected readonly proxy: P;
  protected readonly destroyRef = inject(DestroyRef);

  #state = signal<WsState<T>>({
    connection: 'idle',
    lastEvent: null,
    lastPayload: null,
    error: null,
    subscribedEvents: []
  });

  readonly connection: Signal<WsConnState> = computed(() => this.#state().connection);
  readonly lastEvent = computed(() => this.#state().lastEvent);
  readonly lastPayload = computed(() => this.#state().lastPayload);
  readonly error = computed(() => this.#state().error);
  readonly subscribedEvents = computed(() => this.#state().subscribedEvents);

  constructor(proxy: P) {
    this.proxy = proxy;

    effect(() => {
      const conn = this.proxy.connectionState();
      if (conn !== this.#state().connection) {
        this.#state.update(s => ({ ...s, connection: conn }));
      }
    });

    effect(() => {
      const err = this.proxy.error();
      if (err !== this.#state().error) {
        this.#state.update(s => ({ ...s, error: err }));
      }
    });
  }

  // ── Public API ────────────────────────────────────────────
  connect(): void { this.proxy.connect(); }
  disconnect(): void { this.proxy.disconnect(); }

  send<E extends keyof T>(event: E, payload: T[E]): void {
    this.proxy.send(event, payload);
  }

  listen<E extends keyof T>(event: E): Observable<T[E]> {
    this.#state.update(s => {
      if (s.subscribedEvents.includes(event)) return s;
      return { ...s, subscribedEvents: [...s.subscribedEvents, event] };
    });

    return this.proxy.on(event).pipe(
      tap(payload => {
        this.#state.update(s => ({
          ...s,
          lastEvent: event,
          lastPayload: payload as T[keyof T]
        }));
      })
    );
  }

  ignore<E extends keyof T>(event: E): void {
    this.proxy.off(event);
    this.#state.update(s => ({
      ...s,
      subscribedEvents: s.subscribedEvents.filter(e => e !== event)
    }));
  }

  isConnected(): boolean {
    return this.proxy.connectionState() === 'connected';
  }

  getState(): WsState<T> { return this.#state(); }

  logState(): void {
    const state = this.getState();
    console.group(`📡 ${this.constructor.name} AfrWsStore`);
    console.log('Connection:', state.connection);
    console.log('Last Event:', state.lastEvent);
    console.log('Last Payload:', state.lastPayload);
    console.log('Error:', state.error);
    console.log('Subscribed:', state.subscribedEvents);
    console.groupEnd();
  }
}
