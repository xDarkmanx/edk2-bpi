import { Injectable } from '@angular/core';
import { AfrDialog } from '../dialog';

@Injectable({
  providedIn: 'root'
})
export class DialogService {
  private windows: AfrDialog[] = [];

  add(win: AfrDialog) {
    this.windows.push(win);
  }

  remove(id: string) {
    this.windows = this.windows.filter(w => w.id() !== id);
  }

  open(id: string) {
    const win = this.windows.find(w => w.id() === id);
    if (win) win.open();
  }

  close(id: string) {
    const win = this.windows.find(w => w.id() === id);
    if (win) win.close();
  }
}
