import {
  Component,
  input,
  output,
  ContentChild,
  ContentChildren,
  QueryList,
  TemplateRef
} from "@angular/core";

import { CdkDrag, CdkDragEnd, CdkDragHandle } from '@angular/cdk/drag-drop';
import { NgTemplateOutlet } from '@angular/common';
import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { AfrWindowLegacy } from './legacy/legacy';
import { AfrWindowTabs } from './tabs/tabs';
import { WinTabDirective } from "./directives/window-directive";

@Component({
  selector: 'afr-window',
  imports: [
    FontAwesomeModule,
    NgTemplateOutlet,

    CdkDrag,
    CdkDragHandle,

    AfrWindowLegacy,
    AfrWindowTabs
  ],
  templateUrl: './window.html',
  styleUrl: './window.scss'
})
export class AfrWindow {
  // ── Inputs ────────────────────────────────────────────────
  readonly id = input.required<string | number>();
  readonly wMode = input<'legacy' | 'tabs'>('legacy');
  readonly title = input<string>('');
  readonly wSize = input<string>('');
  readonly wClose = input<boolean>(true);
  readonly left = input(32);
  readonly top = input(32);
  readonly zIndex = input(1000);

  // ── Outputs ───────────────────────────────────────────────
  readonly closed = output<string | number>();
  readonly positionChanged = output<{ x: number; y: number }>();
  readonly tabChange = output<string | number>();

  // ── Content Projection ────────────────────────────────────
  @ContentChild('wActions', { static: false }) actionsTpl?: TemplateRef<unknown>;
  @ContentChild('wContent', { static: false }) contentTpl?: TemplateRef<unknown>;
  @ContentChild('wAction', { static: false }) actionTpl?: TemplateRef<unknown>;
  @ContentChildren(WinTabDirective) winTabs!: QueryList<WinTabDirective>;

  // ── Drag Handler ──────────────────────────────────────────
  onDragEnd(event: CdkDragEnd): void {
    const delta = event.source.getFreeDragPosition();
    event.source.setFreeDragPosition({ x: 0, y: 0 });
    this.positionChanged.emit({ x: delta.x, y: delta.y });
  }

  // ── Events ────────────────────────────────────────────────
  onClose(): void {
    this.closed.emit(this.id());
  }

  onTabSelect(tabId: string | number): void {
    this.tabChange.emit(tabId);
  }
}
