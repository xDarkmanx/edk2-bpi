// directives/select.directive.ts
import { Directive, inject, TemplateRef } from "@angular/core";
import {
  SelectOptions,
  SelectOptionsCtx
} from "../models/select.model";


@Directive({
  selector: '[afrSelOpt]',
})
export class AfrSelOptDirective<T extends SelectOptions = SelectOptions> {
  templateRef = inject(TemplateRef<SelectOptionsCtx<T>>)

  static ngTemplateContextGuard<T extends SelectOptions>(
    _dir: AfrSelOptDirective<T>,
    _ctx: unknown
  ): _ctx is SelectOptionsCtx<T> {
    return true
  }
}
