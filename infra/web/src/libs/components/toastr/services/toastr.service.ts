// notification.service.ts
import { Injectable, signal } from '@angular/core';
import { ToastrItem } from '../models/toastr.model';
import { v4 as uuidv4 } from 'uuid';

@Injectable({
  providedIn: 'root'
})
export class ToastrService {
  private toasts = signal<ToastrItem[]>([]);

  readonly items = this.toasts.asReadonly();
  show(item: Omit<ToastrItem, 'id'>): string {
    const id = uuidv4();
    const notify: ToastrItem = {
      id: id,
      title: item.title,
      msg: item.msg,
      severity: item.severity,
      duration: item.duration ?? 3000
    };

    this.toasts.update(items => [...items, notify]);

    if (notify.duration && notify.duration > 0) {
      setTimeout(() => {
        this.dismiss(id);
      }, notify.duration);
    }

    return id;
  }

  dismiss(id: string): void {
    this.toasts.update(items => items.filter(n => n.id !== id));
  }

  dismissAll(): void {
    this.toasts.set([]);
  }

  error(title: string, msg: string, duration?: number): string {
    return this.show({ title: title, msg: msg, severity: 'error', duration: duration });
  }

  success(title: string, msg: string, duration?: number): string {
    return this.show({ title: title, msg: msg, severity: 'success', duration: duration });
  }

  warning(title: string, msg: string, duration?: number): string {
    return this.show({ title: title, msg: msg, severity: 'warning', duration: duration });
  }

  info(title: string, msg: string, duration?: number): string {
    return this.show({ title: title, msg: msg, severity: 'info', duration: duration });
  }
}
