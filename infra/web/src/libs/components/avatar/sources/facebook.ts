// facebook.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export class Facebook implements Source {
  readonly sourceType: AvatarSource = AvatarSource.FACEBOOK;

  constructor(public sourceId: string) {}

  public getAvatar(size: number): string {
    return (
      `https://graph.facebook.com/${this.sourceId}/picture?width=${size}&height=${size}`
    );
  }
}
