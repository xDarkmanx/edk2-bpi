import {
  Component,
  computed,
  input,
  output,
  signal
} from "@angular/core";
import { NgTemplateOutlet } from "@angular/common";
import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";
import { IconProp } from "@fortawesome/fontawesome-svg-core";
import { NestedBaseModel } from "@afr/common";
import { TreeViewDirective } from "../directives/treeview-directive";

@Component({
  selector: 'afr-treeview-legacy',
  imports: [
    FontAwesomeModule,
    NgTemplateOutlet
  ],
  templateUrl: './legacy.html',
  styleUrl: './legacy.scss'
})
export class AfrTreeviewLegacy<T extends NestedBaseModel> {
  // ── Inputs → Signals ──────────────────────────────────────
  readonly data = input<readonly T[]>([]);
  readonly collapseIcon = input<IconProp>(['fas', 'plus']);
  readonly expandIcon = input<IconProp>(['fas', 'minus']);

  // ── Output → Signal ───────────────────────────────────────
  readonly selChange = output<T | null>();

  // ── Internal State ────────────────────────────────────────
  selNode: T | null = null;
  readonly expanded = signal<Set<number>>(new Set());

  // ── Computed ──────────────────────────────────────────────
  protected readonly visibleNodes = computed(() => {
    const exp = this.expanded();
    return this.data().filter(node => this.isVisible(node, exp));
  });

  readonly nodeView = input.required<TreeViewDirective<T>>();

  // ── Helpers ───────────────────────────────────────────────
  private isVisible(node: T, expSet: Set<number>): boolean {
    if (node.lvl === 1) return true;
    for (const ancestor of this.data()) {
      // Nested Sets: ancestor содержит node, если lkey < node.lkey && rkey > node.rkey
      if (ancestor.lkey < node.lkey && ancestor.rkey > node.rkey && ancestor.lvl < node.lvl) {
        if (!expSet.has(ancestor.lkey)) return false;
      }
    }
    return true;
  }

  protected hasChildren(node: T): boolean {
    return (node.rkey - node.lkey) > 1;
  }

  // ── Events ────────────────────────────────────────────────
  protected onToggle(event: Event, node: T): void {
    event.stopPropagation();
    if (!this.hasChildren(node)) return;

    const current = this.expanded();
    const next = new Set(current);
    if (next.has(node.lkey)) {
      next.delete(node.lkey);
    } else {
      next.add(node.lkey);
    }
    this.expanded.set(next);
  }

  protected onSelect(node: T): void {
    if (this.selNode && this.selNode.lkey === node.lkey) {
      this.selNode = null;
      this.selChange.emit(null);
    } else {
      this.selNode = node;
      this.selChange.emit(node);
    }
  }

  // ── Public API ────────────────────────────────────────────
  expandAll(): void {
    const next = new Set<number>();
    this.data().forEach(n => {
      if (this.hasChildren(n)) next.add(n.lkey);
    });
    this.expanded.set(next);
  }

  collapseAll(): void {
    this.expanded.set(new Set());
  }
}
