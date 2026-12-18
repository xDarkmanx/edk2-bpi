import {
  FaStyle,
  FaIconOption
} from "../models/icon-picker.model";

import * as fas from '@fortawesome/free-solid-svg-icons';
import * as far from '@fortawesome/free-regular-svg-icons';
import * as fab from '@fortawesome/free-brands-svg-icons';

import { IconDefinition } from '@fortawesome/fontawesome-svg-core';

export function getFaIcons(style?: FaStyle): FaIconOption[] {
  const icons: FaIconOption[] = [];

  const packs: { [key: string]: unknown } = {
    fas: fas, far: far, fab: fab
  };

  const styles = style ? [style] : ['fas', 'far', 'fab'];

  for (const s of styles) {
    const pack = packs[s];
    if (!pack) continue;

    for (const [key, value] of Object.entries(pack)) {
      if (isIconDefinition(value) && key.startsWith('fa')) {
        icons.push({
          name: key,
          prefix: s as FaStyle,
          label: value.iconName
        });
      }
    }
  }

  return icons;
}

function isIconDefinition(value: unknown): value is IconDefinition {
  return (
    typeof value === 'object' &&
    value !== null &&
    'iconName' in value &&
    'prefix' in value &&
    'icon' in value &&
    Array.isArray((value as IconDefinition).icon)
  );
}
