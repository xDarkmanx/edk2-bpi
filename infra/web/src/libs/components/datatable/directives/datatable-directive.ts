// directive/datatable-directive.ts
import {
  Directive,
  ContentChild,
  input,
  TemplateRef
} from "@angular/core";

export interface DtHeadContext<T = unknown> {
  $implicit: DtColDirective<T>;
  field: string;
}

export interface DtCellContext<T = unknown> {
  row: T;
  $implicit: unknown;
}

let nextColUid = 0;

@Directive({
  selector: '[afrDtCol]',
})
export class DtColDirective<T = unknown> {
  // ✅ Переводим на Signal Inputs
  readonly uid = nextColUid++;
  readonly field = input.required<string>();
  readonly dthName = input.required<string>();
  readonly dthClass = input<string>('');
  readonly dtcClass = input<string>('');
  readonly width = input<string>('1fr');
  readonly sortable = input<boolean>(false);
  readonly sortPriority = input<number>(0);
  readonly sortIconColor = input<string | undefined>(undefined);
  readonly hasProgress = input<boolean>(false);

  @ContentChild('dtHeadTpl', { read: TemplateRef, descendants: true }) hTpl!: TemplateRef<DtHeadContext<T>>;
  @ContentChild('dtCellTpl', { read: TemplateRef, descendants: true }) cTpl!: TemplateRef<DtCellContext<T>>;
}
