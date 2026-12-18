import {
  Component,
  ElementRef,
  ViewChild,
  ViewEncapsulation,
  input,
  output,
  signal,
  OnInit,
  OnDestroy,
  inject
} from '@angular/core';

import { NgClass } from '@angular/common';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { I18nService } from '@afr/i18n';
import { DialogService } from './services/dialog.service';
import { dialogI18n } from './i18n';

@Component({
  selector: 'afr-dialog',
  imports: [
    NgClass,
    FontAwesomeModule
  ],
  templateUrl: './dialog.html',
  styleUrl: './dialog.scss',
  encapsulation: ViewEncapsulation.None
})
export class AfrDialog implements OnInit, OnDestroy {
  // ── Inputs → Signals ──────────────────────────────────────
  readonly id = input.required<string>();
  readonly dTitle = input<string>('');
  readonly afrDHeader = input(false);
  readonly dAction = input(false);
  readonly dSize = input<string>('');
  readonly btnClose = input(true);

  // ── Output → Signal ───────────────────────────────────────
  readonly dClose = output<void>();

  // ── ViewChild (Оставляем как есть для прямого DOM API) ─────
  @ViewChild('dialog') dialog!: ElementRef<HTMLDialogElement>;

  // ── State → Signal ────────────────────────────────────────
  readonly isOpen = signal(false);

  private dServ = inject(DialogService);
  private body = document.body;

  constructor() {
    // co-location: чанк переводов компонента едет с ним (идемпотентно).
    inject(I18nService).registerChunk(dialogI18n);
  }

  ngOnInit(): void {
    this.dServ.add(this);
  }

  open(): void {
    this.body.classList.add('overflow-hidden');
    this.isOpen.set(true);
    this.dialog?.nativeElement?.showModal();
  }

  close(): void {
    this.body.classList.remove('overflow-hidden');
    this.isOpen.set(false);
    this.dialog?.nativeElement?.close();
    // Если нужно эмитить событие при закрытии:
    // this.dClose.emit();
  }

  ngOnDestroy(): void {
    if (this.isOpen()) {
      this.close();
    }
    this.dServ.remove(this.id());
  }
}
