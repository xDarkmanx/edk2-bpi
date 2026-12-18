// directives/window-directive.ts
import {
  Directive,
  ContentChild,
  TemplateRef,
  input
} from "@angular/core";

import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Directive({
  selector: '[afrWinTab]',
})
export class WinTabDirective {
  readonly tabId = input.required<string | number>();
  readonly tabTitle = input<string>('');
  readonly wIcon = input<boolean>(false);
  readonly tIcon = input<IconProp | undefined>();

  @ContentChild('tBody', { static: true }) tBodyTpl?: TemplateRef<unknown>;
}
