// directive/treeview-directive.ts
import {
  Directive,
  ContentChild,
  TemplateRef
} from "@angular/core";

export interface TreeNodeContext<T = unknown> {
  $implicit: T;
}

@Directive({
  selector: '[afrTreeNode]',
})
export class TreeViewDirective<T = unknown> {
  @ContentChild('nodeTpl', { read: TemplateRef, descendants: true }) nTpl!: TemplateRef<TreeNodeContext<T>>;
}
