import {
  Component,
  ContentChildren,
  QueryList,
  signal
} from '@angular/core';
import {
  NgClass,
  NgTemplateOutlet
} from '@angular/common';

import {
  FontAwesomeModule
} from '@fortawesome/angular-fontawesome';

import { AfrBadge } from '../badge/badge';
import { AfrTabDirective } from './directives/tab-directive';

@Component({
  selector: 'afr-tab',
  imports: [
    NgClass,
    NgTemplateOutlet,

    FontAwesomeModule,

    AfrBadge
  ],
  templateUrl: './tab.html',
  styleUrl: './tab.scss'
})
export class AfrTab {
  protected readonly isActive = signal(0);
  @ContentChildren(AfrTabDirective) tabs!: QueryList<AfrTabDirective>;

  doSetActiveTab(idx: number) {
    this.isActive.set(idx);
  }
}
