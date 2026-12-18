// source.factory.ts
import { Injectable, inject } from "@angular/core";

import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";
import { SourceCreator } from "../types/source.creator";
import { AvatarConfigService } from "../services/avatar-config.service";

import { Facebook } from "../sources/facebook";
import { Twitter } from "../sources/twitter";
import { Google } from "../sources/google";
import { Instagram } from "../sources/instagram";
import { Custom } from "../sources/custom";
import { Initials } from "../sources/initials";
import { Gravatar } from "../sources/gravatar";
import { Skype } from "../sources/skype";
import { Value } from "../sources/value";
import { Vkontakte } from "../sources/vkontakte";
import { Github } from "../sources/github";

import { defaultDisableSrcCache } from "../services/avatar.service";
import { CustomNoCache } from "../sources/custom-no-cache";

@Injectable({
  providedIn: 'root'
})
export class SourceFactory {
  private sources: { [key: string]: SourceCreator } = {};
  private avatarConfigService = inject(AvatarConfigService);

  constructor() {
    const disableSrcCache = this.avatarConfigService.getDisableSrcCache(defaultDisableSrcCache);
    this.sources[AvatarSource.FACEBOOK] = Facebook;
    this.sources[AvatarSource.TWITTER] = Twitter;
    this.sources[AvatarSource.GOOGLE] = Google;
    this.sources[AvatarSource.INSTAGRAM] = Instagram;
    this.sources[AvatarSource.SKYPE] = Skype;
    this.sources[AvatarSource.GRAVATAR] = Gravatar;
    this.sources[AvatarSource.CUSTOM] = disableSrcCache ? CustomNoCache : Custom;
    this.sources[AvatarSource.INITIALS] = Initials;
    this.sources[AvatarSource.VALUE] = Value;
    this.sources[AvatarSource.VKONTAKTE] = Vkontakte;
    this.sources[AvatarSource.GITHUB] = Github;
  }

  public newInstance(sourceType: AvatarSource, sourceValue: string): Source {
    return new this.sources[sourceType](sourceValue);
  }
}
