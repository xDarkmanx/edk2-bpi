// initials.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export class Initials implements Source {
  readonly sourceType: AvatarSource = AvatarSource.INITIALS;

  constructor(public sourceId: string) {}

  public getAvatar(size: number): string {
    return this.getInitials(this.sourceId, size);
  }

  private getInitials(name: string, size: number): string {
    name = name.trim();

    if (!name) {
      return '';
    }

    const initials = name.split(' ');

    if (size && size < initials.length) {
      return this.constructInitials(initials.slice(0, size));
    } else {
      return this.constructInitials(initials);
    }
  }

  private constructInitials(elements: string[]): string {
    if (!elements || !elements.length) {
      return '';
    }

    return elements
      .filter(element => element && element.length > 0)
      .map(element => element[0].toUpperCase())
      .join('');
  }
}
