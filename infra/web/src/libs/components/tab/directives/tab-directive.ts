import {
  Directive,
  ContentChild,
  input,
  TemplateRef
} from "@angular/core";

import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Directive({
  selector: 'afr-tab-item',
})
export class AfrTabDirective {
  readonly tabId = input.required<string>();
  readonly tabTitle = input<string>('');;
  readonly wIcon = input<IconProp | undefined>();
  readonly wToolbarTop = input<boolean>(false);
  readonly wToolbarBottom = input<boolean>(false);
  readonly count = input<number | null>(null);

  @ContentChild('tToolbarTop', { static: true }) tToolbarTopTpl?: TemplateRef<unknown>;
  @ContentChild('tBody', { static: true }) tBodyTpl?: TemplateRef<unknown>;
  @ContentChild('tToolbarBottom', { static: true }) tToolbarBottomTpl?: TemplateRef<unknown>;
}
