import {
  Component,
  input,
  output,
  QueryList,
  signal,
  computed
} from "@angular/core";

import { NgTemplateOutlet } from '@angular/common';
import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";

import { WinTabDirective } from "../directives/window-directive";

@Component({
  selector: 'afr-window-tabs',
  imports: [
    NgTemplateOutlet,
    FontAwesomeModule
  ],
  templateUrl: './tabs.html',
  styleUrl: './tabs.scss'
})
export class AfrWindowTabs {
  readonly tabs = input.required<QueryList<WinTabDirective>>();
  readonly tabChange = output<string | number>();

  // Локальное управление вкладкой (если не контролируется извне)
  #activeLocal = signal<string | number | null>(null);
  readonly activeTabId = computed(() => this.#activeLocal());

  onTabSelect(tabId: string | number): void {
    this.#activeLocal.set(tabId);
    this.tabChange.emit(tabId);
  }
}
