// avatar-config.token.ts
import { InjectionToken } from "@angular/core";
import { AvatarConfig } from "../models/avatar-config";

export const AVATAR_CONFIG = new InjectionToken<AvatarConfig>('avatar.config');
