import { Component, input, TemplateRef } from "@angular/core";
import { NgTemplateOutlet } from "@angular/common";

@Component({
  selector: 'afr-window-legacy',
  imports: [
    NgTemplateOutlet
  ],
  templateUrl: './legacy.html',
  styleUrl: './legacy.scss'
})
export class AfrWindowLegacy {
  readonly contentTpl = input<TemplateRef<unknown>>();
}
