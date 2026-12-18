// custom-no-cache.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export class CustomNoCache implements Source {
  readonly sourceType: AvatarSource = AvatarSource.CUSTOM;

  constructor(public sourceId: string) {}
  public getAvatar(): string {
    const urlSuffix = Math.random();
    return `${this.sourceId}${this.sourceId.indexOf('?') > -1 ? '&' : '?'}_=${urlSuffix}`;
  }
}
