// proxy/ws-proxy.ts
import { Injectable, inject, DestroyRef, signal, Signal, NgZone } from '@angular/core';
import { finalize, Observable, Subject } from 'rxjs';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';

import { io, Socket as IoSocket } from 'socket.io-client';

import { MetaData } from '@afr/common';
import { WsProxyConfig, WsConnState, WsMessage } from '../types/store.types';

import { environment as env } from '@afr/environment';

@Injectable()
export abstract class AfrWsProxy<
  T extends MetaData,
  K extends string = 'event'
> {
  protected readonly destroyRef = inject(DestroyRef);
  protected readonly zone = inject(NgZone);
  protected readonly config: Required<WsProxyConfig>;
  protected transport: WebSocket | IoSocket | null = null;

  readonly #eventSubjects = new Map<keyof T, Subject<unknown>>();
  readonly #subsCount = new Map<keyof T, number>();

  readonly #connectionState = signal<WsConnState>('idle');
  readonly #error = signal<Error | null>(null);

  #reconnectTimer: ReturnType<typeof setTimeout> | null = null;
  #reconnectAttempts = 0;
  #shouldReconnect = false;

  readonly connectionState: Signal<WsConnState> = this.#connectionState.asReadonly();
  readonly error: Signal<Error | null> = this.#error.asReadonly();

  constructor(config: WsProxyConfig) {
    this.config = {
      eventKey: 'event' as K,
      namespace: '',
      path: '/ws/socket.io',
      transports: ['websocket', 'polling'] as const,
      autoConnect: true,
      reconnect: { attempts: 10, delay: 5000 },
      debug: !env.production,
      ...config
    };

    if (this.config.autoConnect) this.connect();
  }
  // ── Connect / Disconnect ──────────────────────────────────

  connect(): void {
    if (this.transport && (this.#isConnected() || this.#isConnecting())) return;
    if (this.#reconnectTimer) {
      clearTimeout(this.#reconnectTimer);
      this.#reconnectTimer = null;
    }
    this.#shouldReconnect = true;
    this.#reconnectAttempts = 0;
    this.#connectionState.set('connecting');
    this.#error.set(null);

    try {
      if (this.config.mode === 'socketio') this.#initSocketIo();
      else this.#initRawWebSocket();
    } catch (err) {
      this.#handleError(err instanceof Error ? err : new Error(String(err)));
    }
  }

  disconnect(): void {
    this.#shouldReconnect = false;
    if (this.#reconnectTimer) {
      clearTimeout(this.#reconnectTimer);
      this.#reconnectTimer = null;
    }
    if (!this.transport) return;
    if (this.config.mode === 'socketio') (this.transport as IoSocket).disconnect();
    else if (this.transport instanceof WebSocket) this.transport.close();

    this.transport = null;
    this.#connectionState.set('disconnected');
  }

  // ── Send (Строгая типизация + обертка в WsMessage) ────────
  send<E extends keyof T>(event: E, payload: T[E]): void {
    if (!this.transport || !this.#isConnected()) {
      this.#handleError(new Error('Cannot send: not connected'));
      return;
    }

    const message: WsMessage<T[E], K> = {
      [this.config.eventKey]: event as string,
      data: payload
    } as WsMessage<T[E], K>;

    if (this.config.mode === 'socketio') {
      (this.transport as IoSocket).emit(event as string, message);
    } else {
      this.transport.send(JSON.stringify(message));
    }

    if (this.config.debug) console.log(`📤 WS [${String(event)}]:`, message);
  }

  // ── Receive (Строго типизированный Observable) ────────────
  on<E extends keyof T>(event: E): Observable<T[E]> {
    let subject = this.#eventSubjects.get(event) as Subject<T[E]> | undefined;

    if (!subject) {
      subject = new Subject<T[E]>();
      this.#eventSubjects.set(event, subject as Subject<unknown>);
      this.#subscribeToTransport(event);
    }

    const currentCount = this.#subsCount.get(event) || 0;
    this.#subsCount.set(event, currentCount + 1);

    return subject.asObservable().pipe(
      takeUntilDestroyed(this.destroyRef),

      finalize(() => {
        const countAfterUnsub = (this.#subsCount.get(event) || 1) - 1;
        this.#subsCount.set(event, countAfterUnsub);

        if (countAfterUnsub <= 0) {
          this.#subsCount.delete(event);
          subject?.complete();

          this.#eventSubjects.delete(event);
          this.#unsubscribeFromTransport(event); // Отписываемся от комнаты в Socket.io
        }
      })
    );
  }

  off<E extends keyof T>(event: E): void {
    const subject = this.#eventSubjects.get(event);
    if (subject) {
      (subject as Subject<unknown>).complete();
      this.#eventSubjects.delete(event);
    }
    this.#unsubscribeFromTransport(event);
  }

  // ── Internals ─────────────────────────────────────────────
  #isConnected(): boolean {
    if (!this.transport) return false;
    if (this.config.mode === 'socketio') return (this.transport as IoSocket).connected;
    return (this.transport as WebSocket).readyState === WebSocket.OPEN;
  }

  #isConnecting(): boolean {
    if (!this.transport) return false;
    if (this.config.mode === 'socketio') {
      const s = this.transport as IoSocket;
      return !s.connected && !s.disconnected;
    }
    return (this.transport as WebSocket).readyState === WebSocket.CONNECTING;
  }

  #initSocketIo(): void {
    const socket = io(this.config.url, {
      path: this.config.path,
      transports: this.config.transports,
      auth: {},
      reconnection: !!this.config.reconnect,
      reconnectionAttempts: this.config.reconnect?.attempts,
      reconnectionDelay: this.config.reconnect?.delay,
    });

    this.transport = socket;

    socket.on('connect', () => {
      this.#connectionState.set('connected');
      if (this.config.debug) console.log(`✅ Socket.IO connected: ${socket.id}`);
    });

    socket.on('connect_error', (err: Error) => this.#handleError(err));
    socket.on('disconnect', () => this.#connectionState.set('disconnected'));

    socket.onAny((...args: unknown[]) => {
      // Нативный колбэк выполняется вне Angular Zone — обёртка zone.run
      // гарантирует change detection для signal-обновлений в подписчиках.
      this.zone.run(() => {
        const eventName = args[0];
        if (typeof eventName !== 'string') return;

        const maybeEnvelope = args[1];

        try {
          let channel: string | undefined;
          if (this.#isRecord(maybeEnvelope)) {
            const rawChannel = maybeEnvelope[this.config.eventKey];
            if (typeof rawChannel === 'string') {
              channel = rawChannel;
            }
          }

          const targetEvent = (channel || eventName) as keyof T;

          const subject = this.#eventSubjects.get(targetEvent);
          if (subject) {
            subject.next(maybeEnvelope as T[keyof T]);
          }

          if (this.config.debug) {
            console.log(`📩 WS [${String(targetEvent)}]:`, maybeEnvelope);
          }
        } catch (e) {
          if (this.config.debug) {
            console.warn(`⚠️ Failed to parse WS message:`, e);
          }
        }
      });
    });
  }

  #initRawWebSocket(): void {
    const ws = new WebSocket(this.config.url);
    this.transport = ws;

    ws.onopen = () => {
      this.#reconnectAttempts = 0;
      this.#connectionState.set('connected');
    };
    ws.onerror = () => this.#connectionState.set('error');
    ws.onclose = () => {
      this.#connectionState.set('disconnected');
      this.#scheduleReconnect();
    };

    ws.onmessage = (evt: MessageEvent) => {
      // Нативный колбэк выполняется вне Angular Zone — обёртка zone.run
      // гарантирует change detection для signal-обновлений в подписчиках.
      this.zone.run(() => {
        try {
          const envelope = JSON.parse(evt.data) as {[key: string]: unknown};

          // 🔹 Динамическое извлечение ключа маршрутизации
          const targetEvent = envelope[this.config.eventKey] as keyof T;
          const payload = envelope['data'] ?? envelope;

          const subject = this.#eventSubjects.get(targetEvent);
          if (subject) {
            subject.next(payload as T[keyof T]);
          }

          if (this.config.debug) {
            console.log(`📩 WS [${String(targetEvent)}]:`, payload);
          }
        } catch (e) {
          this.#handleError(new Error(`Parse error: ${e}`));
        }
      });
    };
  }

  #scheduleReconnect(): void {
    if (!this.#shouldReconnect || !this.config.reconnect) return;

    const max = this.config.reconnect.attempts;
    const delay = this.config.reconnect.delay;

    if (this.#reconnectAttempts >= max) {
      if (this.config.debug) console.log(`❌ WS reconnect: max attempts (${max}) reached`);
      return;
    }

    this.#reconnectAttempts++;
    if (this.config.debug) {
      console.log(`🔄 WS reconnect: attempt ${this.#reconnectAttempts}/${max} in ${delay}ms`);
    }

    this.#reconnectTimer = setTimeout(() => {
      this.#reconnectTimer = null;
      this.zone.run(() => {
        if (!this.#shouldReconnect) return;
        this.#connectionState.set('connecting');
        try {
          if (this.config.mode === 'socketio') this.#initSocketIo();
          else this.#initRawWebSocket();
        } catch (err) {
          this.#handleError(err instanceof Error ? err : new Error(String(err)));
        }
      });
    }, delay);
  }

  #subscribeToTransport(event: keyof T): void {
    if (this.config.mode !== 'socketio') return;

    const socket = this.transport as IoSocket;
    const room = this.#getRoomFromEvent(event);

    if (room && socket.connected) {
      socket.emit('join', room);
      if (this.config.debug) console.log(`📤 WS emit join: ${room}`);
    }
  }

  #unsubscribeFromTransport(event: keyof T): void {
    if (this.config.mode !== 'socketio') return;

    const socket = this.transport as IoSocket;
    const room = this.#getRoomFromEvent(event);

    if (room && socket.connected) {
      socket.emit('leave', room);
      if (this.config.debug) console.log(`📤 WS emit leave: ${room}`);
    }
  }

  #getRoomFromEvent(event: keyof T): string | null {
    const eventName = String(event);

    if (eventName.startsWith('room:')) {
      return eventName.slice(5);
    }

    if (eventName.startsWith('/')) {
      return eventName;
    }

    return null;
  }

  #handleError(err: Error): void {
    this.#error.set(err);
    if (this.config.debug) console.error(`❌ WS Error:`, err);
  }

  #isRecord(value: unknown): value is { [key: string]: unknown } {
    return typeof value === 'object' && value !== null && !Array.isArray(value);
  }
}
