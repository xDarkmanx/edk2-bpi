// skype.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export class Skype implements Source {
  readonly sourceType: AvatarSource = AvatarSource.SKYPE;

  constructor(public sourceId: string) {}

  public getAvatar(): string {
    return `https://api.skype.com/users/${this.sourceId}/profile/avatar`;
  }
}
