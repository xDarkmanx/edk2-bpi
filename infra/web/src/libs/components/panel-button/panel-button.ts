import { Component, input, output } from "@angular/core";

import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";
import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Component({
  selector: 'afr-panel-button',
  imports: [
    FontAwesomeModule
  ],
  templateUrl: './panel-button.html',
  styleUrl: './panel-button.scss'
})
export class AfrPanelButton {
  readonly bTitle = input<string>();
  readonly bIcon = input<IconProp>();
  readonly disabled = input<boolean>(false);
  readonly isPulsed = input<boolean>(false);

  readonly bClick = output<Event>();
}
