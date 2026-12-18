// avatar-config.ts
import { AvatarSource } from "../enums/avatar-source.enum";

export interface AvatarConfig {
  colors?: string[];
  sourcePriorityOrder?: AvatarSource[];
  disableSrcCache?: boolean;
}
