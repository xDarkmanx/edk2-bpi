// twitter.ts
import { Source } from "../models/source";
import { AvatarSource } from "../enums/avatar-source.enum";

export class Twitter implements Source {
  readonly sourceType: AvatarSource = AvatarSource.TWITTER;

  constructor(public sourceId: string) {}

  public getAvatar(size: number): string {
    const twitterImgSize = this.getImageSize(size);
    return `https://twitter.com/${this.sourceId}/profile_image?size=${twitterImgSize}`;
  }

  private getImageSize(size: number): "mini" | "normal" | "bigger" | "original" {
    if (size <= 24) {
      return 'mini';
    }

    if (size <= 48) {
      return 'normal';
    }

    if (size <= 73) {
      return 'bigger';
    }

    return 'original';
  }
}
