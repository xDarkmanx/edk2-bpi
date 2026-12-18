import {
  Component,
  ElementRef,
  HostListener,
  computed,
  inject,
  input,
  output,
  signal,
} from '@angular/core';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';
import { RouterLink } from '@angular/router';

export interface BranchItem {
  readonly name: string;
  readonly isDefault?: boolean;
}

type RefTab = 'branches' | 'tags';

@Component({
  selector: 'afr-branch-selector',
  imports: [FontAwesomeModule, RouterLink],
  templateUrl: './branch-selector.html',
  styleUrl: './branch-selector.scss',
})
export class AfrBranchSelector {
  private host = inject(ElementRef<HTMLElement>);

  readonly branches = input<readonly BranchItem[]>([]);
  readonly tags = input<readonly BranchItem[]>([]);
  readonly selected = input('');
  readonly viewAllLink = input<readonly (string | number)[]>([]);
  readonly viewAllTagsLink = input<readonly (string | number)[]>([]);

  readonly branchSelect = output<string>();

  readonly menuOpen = signal(false);
  readonly searchTerm = signal('');
  readonly activeIndex = signal(0);
  readonly selectedTab = signal<RefTab>('branches');

  readonly currentRefType = computed<'branch' | 'tag'>(() => {
    const sel = this.selected();
    if (this.tags().some((t) => t.name === sel)) return 'tag';
    return 'branch';
  });

  readonly currentRef = computed<BranchItem | null>(() => {
    const sel = this.selected();
    const br = this.branches();
    const tg = this.tags();
    return (
      br.find((b) => b.name === sel) ??
      tg.find((t) => t.name === sel) ??
      br.find((b) => b.isDefault) ??
      br[0] ??
      tg[0] ??
      null
    );
  });

  readonly filteredItems = computed(() => {
    const term = this.searchTerm().toLowerCase().trim();
    const items = this.selectedTab() === 'branches' ? this.branches() : this.tags();
    if (!term) return items;
    return items.filter((item) => item.name.toLowerCase().includes(term));
  });

  toggleMenu(): void {
    this.menuOpen.update((v) => !v);
    if (this.menuOpen()) {
      this.selectedTab.set(this.currentRefType() === 'tag' ? 'tags' : 'branches');
      this.searchTerm.set('');
      this.activeIndex.set(0);
      setTimeout(() => {
        this.host.nativeElement.querySelector('input[type="text"]')?.focus();
      }, 0);
    }
  }

  switchTab(tab: RefTab): void {
    this.selectedTab.set(tab);
    this.searchTerm.set('');
    this.activeIndex.set(0);
    setTimeout(() => {
      this.host.nativeElement.querySelector('input[type="text"]')?.focus();
    }, 0);
  }

  selectItem(item: BranchItem): void {
    this.menuOpen.set(false);
    this.branchSelect.emit(item.name);
  }

  onSearch(evt: Event): void {
    this.searchTerm.set((evt.target as HTMLInputElement).value);
    this.activeIndex.set(0);
  }

  onKeydown(evt: KeyboardEvent): void {
    if (evt.isComposing) return;

    const items = this.filteredItems();
    if (evt.key === 'ArrowDown') {
      evt.preventDefault();
      this.activeIndex.update((i) => Math.min(i + 1, items.length - 1));
      this.scrollActiveIntoView();
    } else if (evt.key === 'ArrowUp') {
      evt.preventDefault();
      this.activeIndex.update((i) => Math.max(i - 1, 0));
      this.scrollActiveIntoView();
    } else if (evt.key === 'Enter') {
      evt.preventDefault();
      const item = items[this.activeIndex()];
      if (item) this.selectItem(item);
    } else if (evt.key === 'Escape') {
      evt.preventDefault();
      this.menuOpen.set(false);
    }
  }

  private scrollActiveIntoView(): void {
    setTimeout(() => {
      const list = this.host.nativeElement.querySelector('[data-branch-list]');
      const active = list?.querySelector(`[data-index="${this.activeIndex()}"]`);
      active?.scrollIntoView({ block: 'nearest' });
    }, 0);
  }

  @HostListener('document:click', ['$event'])
  onDocumentClick(evt: MouseEvent): void {
    if (!this.menuOpen()) return;
    if (!this.host.nativeElement.contains(evt.target as Node)) {
      this.menuOpen.set(false);
    }
  }
}
