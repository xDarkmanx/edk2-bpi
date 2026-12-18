// avatar-config.service.ts
import { Injectable, inject } from "@angular/core";

import { AvatarSource } from "../enums/avatar-source.enum";
import { AVATAR_CONFIG } from "../utils/avatar-config.token";
import { AvatarConfig } from "../models/avatar-config";

@Injectable({
  providedIn: 'root'
})
export class AvatarConfigService {
  userConfig = inject<AvatarConfig>(AVATAR_CONFIG, { optional: true })!;

  public getAvatarSources(defaultSources: AvatarSource[]): AvatarSource[] {
    if (
      this.userConfig &&
      this.userConfig.sourcePriorityOrder &&
      this.userConfig.sourcePriorityOrder.length
    ) {
      const uniqueSources = [...new Set(this.userConfig.sourcePriorityOrder)];
      const validSources = uniqueSources.filter(source =>
        defaultSources.includes(source)
      );
      return [
        ...validSources,
        ...defaultSources.filter(source => !validSources.includes(source))
      ];
    }
    return defaultSources;
  }

  public getAvatarColors(defaultColors: string[]): string[] {
    return (
      (this.userConfig &&
        this.userConfig.colors &&
        this.userConfig.colors.length &&
        this.userConfig.colors) ||
      defaultColors
    );
  }

  public getDisableSrcCache(defaultDisableSrcCache: boolean): boolean {
    if (this.userConfig == null || this.userConfig.disableSrcCache == null) {
      return defaultDisableSrcCache;
    } else {
      return this.userConfig.disableSrcCache;
    }
  }
}
