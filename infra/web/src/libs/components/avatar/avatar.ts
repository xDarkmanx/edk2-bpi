import {
  Component,
  OnChanges,
  SimpleChanges,
  OnDestroy,
  SecurityContext,
  inject,
  input,
  output,
  signal,
  ChangeDetectionStrategy
} from '@angular/core';
import { CommonModule } from '@angular/common';
import { DomSanitizer, SafeUrl } from '@angular/platform-browser';

import { takeWhile, map } from 'rxjs';

import { Source } from './models/source';
import { AvatarSource } from './enums/avatar-source.enum';
import { AsyncSource } from './sources/async-source';
import { SourceFactory } from './factory/source.factory';

import { AvatarService } from './services/avatar.service';

type Style = Partial<CSSStyleDeclaration>;

@Component({
  selector: 'afr-avatar',
  imports: [CommonModule],
  templateUrl: './avatar.html',
  styleUrl: './avatar.scss',
  changeDetection: ChangeDetectionStrategy.OnPush // ✅ Оптимизация для Signals
})
export class AfrAvatar implements OnChanges, OnDestroy {
  private sourceFactory = inject(SourceFactory);
  private avatarService = inject(AvatarService);
  private sanitizer = inject(DomSanitizer);

  // ═══════════════════════════════════════════════════════════
  // SIGNAL INPUTS
  // ═══════════════════════════════════════════════════════════
  readonly round = input(true);
  readonly size = input<string | number>(50);
  readonly textSizeRatio = input(3);
  readonly bgColor = input<string | null>(null);
  readonly fgColor = input('#FFF');
  readonly borderColor = input<string | null>(null);
  readonly style = input<Style>({});
  readonly cornerRadius = input<string | number>(0);

  // Источники аватара
  readonly facebook = input<string | null>(null);
  readonly twitter = input<string | null>(null);
  readonly google = input<string | null>(null);
  readonly instagram = input<string | null>(null);
  readonly vkontakte = input<string | null>(null);
  readonly skype = input<string | null>(null);
  readonly gravatar = input<string | null>(null);
  readonly github = input<string | null>(null);
  readonly custom = input<string | null>(null);

  readonly alt = input<string | null>(null);
  readonly initials = input<string | null>(null);
  readonly value = input<string | null>(null);
  readonly referrerpolicy = input<string | null>(null);
  readonly placeholder = input('');
  readonly initialsSize = input<string | number>(0);

  // ═══════════════════════════════════════════════════════════
  // SIGNAL OUTPUT
  // ═══════════════════════════════════════════════════════════
  readonly clickOnAvatar = output<Source>();

  // ═══════════════════════════════════════════════════════════
  // STATE SIGNALS
  // ═══════════════════════════════════════════════════════════
  readonly isAlive = signal(true);
  readonly avatarSrc = signal<SafeUrl | null>(null);
  readonly avatarAlt = signal<string | null>(null);
  readonly avatarText = signal<string | null>(null);
  readonly avatarStyle = signal<Style>({});
  readonly hostStyle = signal<Style>({});
  readonly currentIndex = signal(-1);
  readonly sources = signal<Source[]>([]);

  // ═══════════════════════════════════════════════════════════
  // LIFECYCLE
  // ═══════════════════════════════════════════════════════════
  ngOnChanges(changes: SimpleChanges): void {
    for (const propName in changes) {
      if (this.avatarService.isSource(propName)) {
        const sourceType = AvatarSource[propName.toUpperCase() as keyof typeof AvatarSource];
        const currentValue = changes[propName].currentValue;

        if (currentValue && typeof currentValue === 'string') {
          this.addSource(sourceType, currentValue);
        } else {
          const sanitized = this.sanitizer.sanitize(SecurityContext.URL, currentValue);
          if (sanitized) {
            this.addSource(sourceType, sanitized);
          } else {
            this.removeSource(sourceType);
          }
        }
      }
    }
    this.initializeAvatar();
  }

  ngOnDestroy(): void {
    this.isAlive.set(false);
  }

  // ═══════════════════════════════════════════════════════════
  // PUBLIC METHODS
  // ═══════════════════════════════════════════════════════════
  onAvatarClicked(): void {
    const idx = this.currentIndex();
    const srcs = this.sources();
    if (idx >= 0 && idx < srcs.length) {
      this.clickOnAvatar.emit(srcs[idx]);
    }
  }

  fetchAvatarSource(): void {
    const srcs = this.sources();
    const prevIdx = this.currentIndex();

    // Помечаем предыдущий источник как упавший
    if (prevIdx >= 0 && prevIdx < srcs.length) {
      this.avatarService.markSourceAsFailed(srcs[prevIdx]);
    }

    const source = this.findNextSource();
    if (!source) return;

    if (this.avatarService.isTextAvatar(source.sourceType)) {
      this.buildTextAvatar(source);
      this.avatarSrc.set(null);
    } else {
      this.buildImageAvatar(source);
    }
  }

  // ═══════════════════════════════════════════════════════════
  // PRIVATE METHODS
  // ═══════════════════════════════════════════════════════════
  private findNextSource(): Source | null {
    let idx = this.currentIndex();
    const srcs = this.sources();

    while (++idx < srcs.length) {
      const source = srcs[idx];
      if (source && !this.avatarService.sourceHasFailedBefore(source)) {
        this.currentIndex.set(idx);
        return source;
      }
    }
    return null;
  }

  private initializeAvatar(): void {
    this.currentIndex.set(-1);
    if (this.sources().length > 0) {
      this.sortAvatarSources();
      this.fetchAvatarSource();
      this.hostStyle.set({
        width: this.size() + 'px',
        height: this.size() + 'px'
      });
    }
  }

  private sortAvatarSources(): void {
    this.sources.update(srcs =>
      [...srcs].sort((a, b) =>
        this.avatarService.compareSources(a.sourceType, b.sourceType)
      )
    );
  }

  private buildTextAvatar(avatarSource: Source): void {
    this.avatarText.set(avatarSource.getAvatar(+this.initialsSize()));
    this.avatarStyle.set(this.getInitialsStyle(avatarSource.sourceId));
  }

  private buildImageAvatar(avatarSource: Source): void {
    this.avatarStyle.set(this.getImageStyle());

    if (avatarSource instanceof AsyncSource) {
      this.fetchAndProcessAsyncAvatar(avatarSource);
    } else {
      const url = avatarSource.getAvatar(+this.size());
      // Sanitize URL перед bypass: synchronous-источники (gravatar, custom)
      // могут содержать raw-URL — bypassSecurityTrustUrl без проверки давал бы
      // XSS-смежный вектор при появлении пользовательского URL. sanitize(URL)
      // возвращает null для опасных → fallback на placeholder.
      const safe = this.sanitizer.sanitize(SecurityContext.URL, url);
      this.avatarSrc.set(safe ? this.sanitizer.bypassSecurityTrustUrl(safe) : null);
      this.avatarAlt.set(safe ?? url);
    }
  }

  private getInitialsStyle(avatarValue: string): Style {
    return {
      textAlign: 'center',
      borderRadius: this.round() ? '100%' : this.cornerRadius() + 'px',
      border: this.borderColor() ? `1px solid ${this.borderColor()}` : '',
      textTransform: 'uppercase',
      color: this.fgColor(),
      backgroundColor: this.bgColor() ?? this.avatarService.getRandomColor(avatarValue),
      font: `${Math.floor(+this.size() / this.textSizeRatio())}px Helvetica, Arial, sans-serif`,
      lineHeight: `${this.size()}px`,
      ...this.style()
    };
  }

  private getImageStyle(): Style {
    return {
      maxWidth: '100%',
      borderRadius: this.round() ? '50%' : this.cornerRadius() + 'px',
      border: this.borderColor() ? `1px solid ${this.borderColor()}` : '',
      width: `${this.size()}px`,
      height: `${this.size()}px`,
      ...this.style()
    };
  }

  private fetchAndProcessAsyncAvatar(source: AsyncSource): void {
    if (this.avatarService.sourceHasFailedBefore(source)) return;

    this.avatarService
      .fetchAvatar(source.getAvatar(+this.size()))
      .pipe(
        takeWhile(() => this.isAlive()),
        map(response => source.processResponse(response, +this.size()))
      )
      .subscribe({
        next: avatarSrc => this.avatarSrc.set(avatarSrc),
        error: () => this.fetchAvatarSource()
      });
  }

  private addSource(sourceType: AvatarSource, sourceValue: string): void {
    this.sources.update(srcs => {
      const idx = srcs.findIndex(s => s.sourceType === sourceType);
      if (idx !== -1) {
        // Обновляем существующий источник, возвращаем новый массив для триггера сигнала
        const updated = [...srcs];
        updated[idx].sourceId = sourceValue;
        return updated;
      }
      return [...srcs, this.sourceFactory.newInstance(sourceType, sourceValue)];
    });
  }

  private removeSource(sourceType: AvatarSource): void {
    this.sources.update(srcs => srcs.filter(s => s.sourceType !== sourceType));
  }
}
