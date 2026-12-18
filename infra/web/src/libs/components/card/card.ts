import {
  Component,
  input,
  ContentChild,
  TemplateRef
} from "@angular/core";
import { NgTemplateOutlet } from "@angular/common";

@Component({
  selector: 'afr-card',
  imports: [
    NgTemplateOutlet
  ],
  templateUrl: './card.html',
  styleUrl: './card.scss'
})
export class AfrCard {
  readonly cTitle = input<string>('');
  readonly cStyle = input<string>('w-56 h-28 bg-blue-500');

  @ContentChild('cTitle', { static: false }) cTitleTpl?: TemplateRef<unknown>;
  @ContentChild('cBody', { static: false }) cBodyTpl?: TemplateRef<unknown>;
}
