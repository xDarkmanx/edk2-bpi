// source.ts
import { AvatarSource } from "../enums/avatar-source.enum";

export interface Source {
  readonly sourceType: AvatarSource;
  sourceId: string;
  getAvatar(size: number): string;
}
