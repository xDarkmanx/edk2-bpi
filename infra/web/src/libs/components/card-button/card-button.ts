import { Component, input, output } from "@angular/core";

import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";
import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Component({
  selector: 'afr-card-button',
  imports: [
    FontAwesomeModule
  ],
  templateUrl: './card-button.html',
  styleUrl: './card-button.scss'
})
export class AfrCardButton {
  readonly bTitle = input<string>();
  readonly bIcon = input<IconProp>();
  readonly disabled = input<boolean>(false);
  readonly isPulsed = input<boolean>(false);

  readonly bClick = output<Event>();
}
