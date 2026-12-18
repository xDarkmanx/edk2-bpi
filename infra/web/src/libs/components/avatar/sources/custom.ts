// custom.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export class Custom implements Source {
  readonly sourceType: AvatarSource = AvatarSource.CUSTOM;

  constructor(public sourceId: string) {}

  public getAvatar(): string {
    return this.sourceId;
  }
}
