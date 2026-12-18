// async-source.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export abstract class AsyncSource implements Source {
  readonly abstract sourceType: AvatarSource;
  protected constructor(public sourceId: string) {}

  abstract getAvatar(size: number): string;
  abstract processResponse(data: unknown, size?: number): string | null;
}
