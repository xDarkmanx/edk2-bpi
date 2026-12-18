import { IconDefinition } from '@fortawesome/fontawesome-svg-core';

export type FaStyle = 'fas' | 'far' | 'fab';

export interface FaIconOption {
  name: string;
  prefix: FaStyle;
  label: string;
}

export interface IconPack {
  [key: string]: IconDefinition
};
