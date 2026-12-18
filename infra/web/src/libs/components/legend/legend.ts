import {
  Component,
  effect,
  input,
  signal,
} from "@angular/core";

import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";
import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Component({
  selector: 'afr-legend',
  imports: [
    FontAwesomeModule
  ],
  templateUrl: './legend.html',
  styleUrl: './legend.scss'
})
export class AfrLegend {
  readonly title = input.required<string>();
  readonly icon = input<IconProp>();
  readonly isOpen = input<boolean>(false);
  readonly isCollapse = input<boolean>(true);

  protected readonly _expanded = signal(this.isOpen());

  constructor() {
    effect(() => {
      this.isOpen();

      this._expanded.set(this.isOpen());
    })
  }

  protected toggle(): void {
    this._expanded.update(v => !v);
  }
}
