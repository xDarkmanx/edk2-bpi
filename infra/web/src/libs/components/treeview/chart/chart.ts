import {
  Component,
  ElementRef,
  input,
  ViewChild,
  AfterViewInit,
  OnDestroy,
  signal,
  computed,
  effect,
  output
} from "@angular/core";

import { PercentPipe, DecimalPipe, NgTemplateOutlet } from "@angular/common";
import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";

import { NestedBaseModel, NestedNodeItem } from "@afr/common";
import { TreeViewDirective } from "../directives/treeview-directive";

// ── Helper type for SVG connections ─────────────────────────
interface Connection {
  id: string;
  d: string; // SVG path data
}

@Component({
  selector: 'afr-treeview-chart',
  imports: [
    FontAwesomeModule,
    PercentPipe,
    DecimalPipe,
    NgTemplateOutlet
  ],
  templateUrl: './chart.html',
  styleUrl: './chart.scss'
})
export class AfrTreeviewChart<T extends NestedBaseModel> implements AfterViewInit, OnDestroy {
  readonly data = input<readonly T[]>([]);
  readonly mmapVisible = signal(false);
  readonly addRoot = output<Event>();

  readonly nodeView = input.required<TreeViewDirective<T>>();
  @ViewChild('viewport') viewportRef!: ElementRef<HTMLDivElement>;

  // ── Minimap State (остаётся на Canvas) ───────────────────
  private mmapRef?: ElementRef<HTMLCanvasElement>;
  private mmapCtx?: CanvasRenderingContext2D;
  private mmapRenderScale = 0;
  private isDraggingMmap = false;
  private lastMmapMouse = { x: 0, y: 0 };
  private readonly mmapScale = 0.08;

  @ViewChild('mmapCanvas') set setMmapCanvas(el: ElementRef<HTMLCanvasElement> | undefined) {
    this.mmapRef = el;
    if (el) this.initMmap();
    else this.mmapCtx = undefined;
  }

  readonly viewportRect = signal({ x: 0, y: 0, w: 0, h: 0 });

  // ── Layout Constants ──────────────────────────────────────
  readonly nodeW = 216;
  readonly nodeH = 96;
  readonly lvlHeight = 140;
  readonly nodeGapX = 20;

  // ── Viewport State ────────────────────────────────────────
  readonly zoom = signal(1.0);
  readonly pan = signal({ x: 50, y: 50 });

  // ── Layout Cache ──────────────────────────────────────────
  private cachedNodes: NestedNodeItem<T>[] | null = null;
  private cachedDataHash: string | null = null;
  protected readonly canvasSize = computed(() => {
    const nodes = this.getLayoutNodes();
    if (!nodes.length) return { w: 100, h: 100 };

    let maxX = 0, maxY = 0;
    nodes.forEach(n => {
      maxX = Math.max(maxX, (n.pixelX ?? 0) + this.nodeW + 100);
      maxY = Math.max(maxY, (n.pixelY ?? 0) + this.nodeH + 100);
    });
    return { w: Math.max(maxX, 800), h: Math.max(maxY, 600) }; // минимум 800x600
  });

  // ── Computed: nodes & connections for template ────────────
  protected readonly visibleNodes = computed(() => this.getLayoutNodes());
  protected readonly connections = computed(() => {
    const nodes = this.getLayoutNodes();
    return this.calculateConnections(nodes);
  });
  private resizeObserver?: ResizeObserver;

  // ── Interaction State ─────────────────────────────────────
  private isPanning = false;
  private lastMouse = { x: 0, y: 0 };

  constructor() {
    effect(() => {
      this.data();

      this.cachedNodes = null;
      this.cachedDataHash = null;
    });

    effect(() => {
      this.visibleNodes();
      this.zoom();
      this.pan();

      if (this.mmapVisible() && this.mmapCtx) {
        this.renderMmap();
      }
    });
  }

  ngAfterViewInit(): void {
    this.centerView();

    this.resizeObserver = new ResizeObserver(() => {
      this.centerView();
    });
    this.resizeObserver.observe(this.viewportRef.nativeElement);
  }

  ngOnDestroy(): void {
    this.resizeObserver?.disconnect();
    window.removeEventListener('mousemove', this.onMouseMove);
    window.removeEventListener('mouseup', this.onMouseUp);
    window.removeEventListener('mousemove', this.onMmapDragMove);
    window.removeEventListener('mouseup', this.onMmapDragEnd);
  }

  // ── Minimap Init ──────────────────────────────────────────
  private initMmap(): void {
    if (!this.mmapRef) return;
    const canvas = this.mmapRef.nativeElement;
    const dpr = window.devicePixelRatio || 1;
    canvas.width = 192 * dpr;
    canvas.height = 128 * dpr;
    this.mmapCtx = canvas.getContext('2d')!;
    this.mmapCtx.scale(dpr, dpr);

    this.renderMmap();
  }

  // ── Viewport Events (Zoom/Pan) ────────────────────────────
  protected onWheel = (e: WheelEvent): void => {
    e.preventDefault();
    const viewport = this.viewportRef.nativeElement;
    const rect = viewport.getBoundingClientRect();
    const mouseX = e.clientX - rect.left;
    const mouseY = e.clientY - rect.top;

    const delta = e.deltaY > 0 ? 0.9 : 1.1;
    const oldZoom = this.zoom();
    const newZoom = Math.max(0.5, Math.min(1.3, oldZoom * delta));

    const ratio = newZoom / oldZoom;
    this.pan.update(p => ({
      x: mouseX - (mouseX - p.x) * ratio,
      y: mouseY - (mouseY - p.y) * ratio
    }));
    this.zoom.set(newZoom);
  };

  protected onMouseDown = (e: MouseEvent): void => {
    if (e.button !== 0) return;
    e.preventDefault();
    this.isPanning = true;
    this.lastMouse = { x: e.clientX, y: e.clientY };
    this.viewportRef.nativeElement.style.cursor = 'grabbing';
    window.addEventListener('mousemove', this.onMouseMove);
    window.addEventListener('mouseup', this.onMouseUp);
  };

  private onMouseMove = (e: MouseEvent): void => {
    if (!this.isPanning) return;
    const dx = e.clientX - this.lastMouse.x;
    const dy = e.clientY - this.lastMouse.y;
    this.pan.update(p => ({ x: p.x + dx, y: p.y + dy }));
    this.lastMouse = { x: e.clientX, y: e.clientY };
  };

  private onMouseUp = (): void => {
    this.isPanning = false;
    this.viewportRef.nativeElement.style.cursor = 'grab';
    window.removeEventListener('mousemove', this.onMouseMove);
    window.removeEventListener('mouseup', this.onMouseUp);
  };

  // ── Public API (Toolbar) ──────────────────────────────────
  zoomIn(): void { this.zoom.update(z => Math.min(1.3, z * 1.2)); }
  zoomOut(): void { this.zoom.update(z => Math.max(0.5, z / 1.2)); }
  resetView(): void { this.zoom.set(1.0); this.pan.set({ x: 50, y: 50 }); }

  private centerView(): void {
    const nodes = this.getLayoutNodes();
    if (!nodes.length) return;

    const viewport = this.viewportRef.nativeElement;
    const vw = viewport.clientWidth;
    const vh = viewport.clientHeight;

    // Считаем реальные границы дерева
    let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity;
    nodes.forEach(n => {
      const x = n.pixelX ?? 0;
      const y = n.pixelY ?? 0;
      minX = Math.min(minX, x);
      maxX = Math.max(maxX, x + this.nodeW);
      minY = Math.min(minY, y);
      maxY = Math.max(maxY, y + this.nodeH);
    });

    const treeW = maxX - minX;
    const treeH = maxY - minY;

    // Центрируем дерево относительно вьюпорта
    const targetX = (vw - treeW) / 2 - minX;
    const targetY = (vh - treeH) / 2 - minY;

    this.pan.set({ x: targetX, y: targetY });
  }

  // ── Layout Cache ──────────────────────────────────────────
  private getDataHash(data: readonly T[]): string {
    return data.map(d => d.lkey).join(',');
  }

  private getLayoutNodes(): NestedNodeItem<T>[] {
    const data = this.data();
    const hash = this.getDataHash(data);

    if (this.cachedNodes && this.cachedDataHash === hash) {
      return this.cachedNodes;
    }

    const nodes = this.calculateLayout(data);
    this.cachedNodes = nodes;
    this.cachedDataHash = hash;
    return nodes;
  }

  // ── Layout Engine (без изменений — та же математика!) ─────
  private calculateLayout(data: readonly T[]): NestedNodeItem<T>[] {
    if (!data.length) return [];
    const tree = this.buildTree(data);
    this.calculateSubtreeWidths(tree);
    this.assignCoordinates(tree, 0, 0);
    const flat = this.flattenTree(tree);
    this.shiftToPositive(flat);
    return flat;
  }

  private calculateSubtreeWidths(node: NestedNodeItem<T>): number {
    if (!node.children?.length) {
      node.subtreeWidth = this.nodeW;
      return this.nodeW;
    }
    let total = 0;
    for (const child of node.children) {
      total += this.calculateSubtreeWidths(child);
    }
    total += (node.children.length - 1) * this.nodeGapX;
    node.subtreeWidth = total;
    return total;
  }

  private assignCoordinates(node: NestedNodeItem<T>, x: number, y: number): void {
    node.pixelX = x;
    node.pixelY = y;
    if (!node.children?.length) return;

    const blockWidth = node.subtreeWidth!;
    const startX = x + (this.nodeW - blockWidth) / 2;
    let currentX = startX;

    for (const child of node.children) {
      this.assignCoordinates(child, currentX, y + this.lvlHeight);
      currentX += child.subtreeWidth! + this.nodeGapX;
    }
  }

  private shiftToPositive(nodes: NestedNodeItem<T>[]): void {
    let minX = Infinity;
    nodes.forEach(n => { minX = Math.min(minX, n.pixelX!); });
    const shiftX = -minX + 40;
    nodes.forEach(n => { n.pixelX! += shiftX; });
  }

  private buildTree(data: readonly T[]): NestedNodeItem<T> {
    // 1. Сортируем (если бекенд не гарантирует порядок)
    const sorted = [...data].sort((a, b) => a.lkey - b.lkey);

    const map = new Map<number, NestedNodeItem<T>>();
    let root: NestedNodeItem<T> | undefined;

    // Стек предков для O(N) поиска
    const stack: NestedNodeItem<T>[] = [];

    for (const item of sorted) {
      const node: NestedNodeItem<T> = { ...item, children: [], subtreeWidth: 0, pixelX: 0, pixelY: 0 };
      map.set(node.lkey, node);
      if (node.lvl === 1) {
        root = node;
        stack.length = 0; // Сбрасываем стек на корне
      } else {
        // Снимаем со стека всё, что не родитель (lvl >= текущего)
        while (stack.length > 0 && stack[stack.length - 1].lvl >= node.lvl) {
          stack.pop();
        }
        // Тот, кто остался на вершине стека — 100% наш прямой родитель!
        const parent = stack[stack.length - 1];
        if (parent) parent.children!.push(node);
      }
      stack.push(node); // Текущий нод становится кандидатом в родители для следующих
    }

    return root!;
  }

  private flattenTree(node: NestedNodeItem<T>, result: NestedNodeItem<T>[] = []): NestedNodeItem<T>[] {
    result.push(node);
    (node.children || []).forEach(child => this.flattenTree(child, result));
    return result;
  }

  // ── SVG Connections Generator ─────────────────────────────
  private calculateConnections(nodes: NestedNodeItem<T>[]): Connection[] {
    const connections: Connection[] = [];

    nodes.forEach(parent => {
      if (!parent.children?.length) return;

      const pCx = parent.pixelX! + this.nodeW / 2;
      const pBottom = parent.pixelY! + this.nodeH;
      const midY = pBottom + this.lvlHeight / 2;

      const firstChild = parent.children[0];
      const lastChild = parent.children[parent.children.length - 1];

      const firstCx = firstChild.pixelX! + this.nodeW / 2;
      const lastCx = lastChild.pixelX! + this.nodeW / 2;
      const cTop = firstChild.pixelY!; // Y одинаковый для всех детей

      // Строим SVG Path:
      let d = `M ${pCx} ${pBottom} L ${pCx} ${midY}`; // 1. Ножка от родителя

      // 2. Горизонтальная шина (от первого до последнего ребёнка)
      // Используем M, чтобы "перепрыгнуть" к началу шины, не рисуя диагональ
      d += ` M ${firstCx} ${midY} L ${lastCx} ${midY}`;

      // 3. Вертикальные спуски к каждому ребёнку
      parent.children.forEach(child => {
        const cCx = child.pixelX! + this.nodeW / 2;
        d += ` M ${cCx} ${midY} L ${cCx} ${cTop}`;
      });

      connections.push({
        id: `conn-${parent.lkey}`,
        d: d
      });
    });

    return connections;
  }

  // ── Minimap Rendering (остаётся Canvas) ───────────────────
  private renderMmap(): void {
    if (!this.mmapCtx) return;
    const ctx = this.mmapCtx;
    const width = 192, height = 128;

    ctx.clearRect(0, 0, width, height);
    ctx.fillStyle = '#f8fafc';
    ctx.fillRect(0, 0, width, height);

    const nodes = this.getLayoutNodes();
    if (!nodes.length) return;

    let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity;
    nodes.forEach(n => {
      minX = Math.min(minX, n.pixelX!);
      maxX = Math.max(maxX, n.pixelX! + this.nodeW);
      minY = Math.min(minY, n.pixelY!);
      maxY = Math.max(maxY, n.pixelY! + this.nodeH);
    });

    const treeW = maxX - minX, treeH = maxY - minY;
    const padding = 8;
    const scale = Math.min(
      (width - padding * 2) / treeW,
      (height - padding * 2) / treeH,
      this.mmapScale
    );
    this.mmapRenderScale = scale;

    const offsetX = (width - treeW * scale) / 2 - minX * scale;
    const offsetY = (height - treeH * scale) / 2 - minY * scale;

    // Connections
    ctx.strokeStyle = '#cbd5e1';
    ctx.lineWidth = 1;
    nodes.forEach(parent => {
      if (!parent.children?.length) return;
      parent.children.forEach(child => {
        ctx.beginPath();
        ctx.moveTo(
          (parent.pixelX! + this.nodeW/2) * scale + offsetX,
          (parent.pixelY! + this.nodeH) * scale + offsetY
        );
        ctx.lineTo(
          (child.pixelX! + this.nodeW/2) * scale + offsetX,
          child.pixelY! * scale + offsetY
        );
        ctx.stroke();
      });
    });

    // Nodes
    nodes.forEach(n => {
      ctx.fillStyle = '#3b82f6';
      ctx.fillRect(
        n.pixelX! * scale + offsetX,
        n.pixelY! * scale + offsetY,
        this.nodeW * scale,
        this.nodeH * scale * 0.6
      );
    });

    this.updateViewportRect(scale, offsetX, offsetY);
  }

  // ── Minimap Drag (без изменений) ──────────────────────────
  protected onMmapDragStart(e: MouseEvent): void {
    e.preventDefault();
    this.isDraggingMmap = true;
    this.lastMmapMouse = { x: e.clientX, y: e.clientY };
    window.addEventListener('mousemove', this.onMmapDragMove);
    window.addEventListener('mouseup', this.onMmapDragEnd);
  }

  protected onMmapDragMove = (e: MouseEvent): void => {
    if (!this.isDraggingMmap || this.mmapRenderScale <= 0) return;
    const dx = e.clientX - this.lastMmapMouse.x;
    const dy = e.clientY - this.lastMmapMouse.y;
    this.lastMmapMouse = { x: e.clientX, y: e.clientY };
    this.pan.update(p => ({
      x: p.x - (dx * this.zoom()) / this.mmapRenderScale,
      y: p.y - (dy * this.zoom()) / this.mmapRenderScale
    }));
  };

  protected onMmapDragEnd = (): void => {
    this.isDraggingMmap = false;
    window.removeEventListener('mousemove', this.onMmapDragMove);
    window.removeEventListener('mouseup', this.onMmapDragEnd);
  };

  private updateViewportRect(
    scale: number, offsetX: number, offsetY: number
  ): void {
    const clipEl = this.viewportRef.nativeElement.parentElement;
    if (!clipEl) return;

    const clipW = clipEl.clientWidth;
    const clipH = clipEl.clientHeight;

    const viewW = clipW / this.zoom();
    const viewH = clipH / this.zoom();

    const pan = this.pan();

    this.viewportRect.set({
      x: (-pan.x / this.zoom()) * scale + offsetX,
      y: (-pan.y / this.zoom()) * scale + offsetY,
      w: viewW * scale,  // ← теперь правильная ширина
      h: viewH * scale
    });
  }

  // ── Public API (заглушки) ─────────────────────────────────
  expandAll(): void { return; }
  collapseAll(): void { return; }
  toggleMinimap(): void { this.mmapVisible.update(v => !v); }
  onToggleOrientation(): void { return; }
}
