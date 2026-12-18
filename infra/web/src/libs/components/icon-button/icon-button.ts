import {
  Component,
  input,
  output
} from "@angular/core";

import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";
import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Component({
  selector: 'afr-icon-button',
  imports: [
    FontAwesomeModule
  ],
  templateUrl: './icon-button.html',
  styleUrl: './icon-button.scss'
})
export class AfrIconButton {
  readonly bTitle = input<string>('');
  readonly bIcon = input<IconProp>();
  readonly disabled = input<boolean>();
  readonly isPulsed = input<boolean>();

  readonly bClick = output<Event>();

  doBtnClick(evt: Event) {
    this.bClick.emit(evt);
  }
}
