import { Component, input, output } from "@angular/core";

import { FontAwesomeModule } from "@fortawesome/angular-fontawesome";
import { IconProp } from "@fortawesome/fontawesome-svg-core";

@Component({
  selector: 'afr-roles-button',
  imports: [
    FontAwesomeModule
  ],
  templateUrl: './roles-button.html',
  styleUrl: './roles-button.scss'
})
export class AfrRolesButton {
  readonly bTitle = input<string>();
  readonly bIcon = input<IconProp>();
  readonly disabled = input<boolean>(false);
  readonly isPulsed = input<boolean>(false);

  readonly bClick = output<Event>();
}
