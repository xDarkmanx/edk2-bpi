import {
  Component,
  input,
  output,
  ViewChild,
  ContentChild,
} from "@angular/core";
import { IconProp } from "@fortawesome/fontawesome-svg-core";
import { NestedBaseModel } from "@afr/common";

import { AfrTreeviewLegacy } from './legacy/legacy';
import { AfrTreeviewChart } from './chart/chart';
import { TreeViewDirective } from "./directives/treeview-directive";

@Component({
  selector: 'afr-treeview',
  imports: [
    AfrTreeviewLegacy,
    AfrTreeviewChart
  ],
  templateUrl: './treeview.html',
  styleUrl: './treeview.scss'
})
export class AfrTreeview<T extends NestedBaseModel> {
  // ── Inputs ────────────────────────────────────────────────
  readonly viewMode = input<'legacy' | 'chart'>('legacy');
  readonly data = input<readonly T[]>([]);
  readonly collapseIcon = input<IconProp>(['fas', 'plus']);
  readonly expandIcon = input<IconProp>(['fas', 'minus']);

  // ── Outputs ───────────────────────────────────────────────
  readonly selChange = output<T | null>();
  readonly addRoot = output<Event>();

  // ── Content Projection (пробрасываем в активный режим) ───
  @ContentChild(TreeViewDirective) nodeView!: TreeViewDirective<T>;

  // ── ViewChild для делегирования публичных методов ─────────
  @ViewChild(AfrTreeviewLegacy) private legacyRef?: AfrTreeviewLegacy<T>;
  @ViewChild(AfrTreeviewChart) private chartRef?: AfrTreeviewChart<T>;

  // ── Public API (делегирование в активный режим) ───────────
  expandAll(): void {
    if (this.viewMode() === 'legacy') {
      this.legacyRef?.expandAll();
    }
    else if (this.viewMode() === 'chart') {
      this.chartRef?.expandAll();
    }
  }

  collapseAll(): void {
    if (this.viewMode() === 'legacy') {
      this.legacyRef?.collapseAll();
    }
    else if (this.viewMode() === 'chart') {
      this.chartRef?.collapseAll();
    }
  }

}
