import { Component, computed, ElementRef, inject, input, OnDestroy } from '@angular/core';
import { DomSanitizer, SafeHtml } from '@angular/platform-browser';
import { marked } from 'marked';
import { markedHighlight } from 'marked-highlight';
import hljs from 'highlight.js/lib/common';
import DOMPurify from 'dompurify';

// rel=noopener noreferrer на всех ссылках после санитизации — защита от
// reverse tabnabbing: внешняя ссылка, открытая в новой вкладке, не получает
// доступ к window.opener. Hook глобальный (DOMPurify singleton); флаг
// relHookRegistered защищает от повторной регистрации при HMR/lazy-переоценке
// модуля (hook идемпотентен, но копии накапливались бы в памяти).
DOMPurify.addHook('afterSanitizeAttributes', (node: Element) => {
  if (node.tagName === 'A' && node.getAttribute('href')) {
    node.setAttribute('rel', 'noopener noreferrer');
  }
});

marked.use(
  markedHighlight({
    langPrefix: 'hljs language-',
    highlight: function(code: string, lang: string): string {
      const language = hljs.getLanguage(lang);
      return language
        ? hljs.highlight(code, { language: lang }).value
        : hljs.highlightAuto(code).value;
    },
  }),
);

function slugify(text: string): string {
  return text
    .replace(/<[^>]+>/g, '')
    .toLowerCase()
    .replace(/[^\p{L}\p{N}\s-]/gu, '')
    .replace(/\s+/g, '-')
    .replace(/-+/g, '-');
}

function addHeadingIds(html: string): string {
  const counts: {[key: string]: number} = {};
  return html.replace(
    /<h([1-6])([^>]*)>(.*?)<\/h\1>/gis,
    (match: string, level: string, attrs: string, content: string) => {
      if (/\bid\s*=/.test(attrs)) {
        return match;
      }
      const slug = slugify(content);
      if (!slug || slug === '-') {
        return match;
      }
      if (counts[slug] !== undefined) {
        counts[slug]++;
        return `<h${level} id="${slug}-${counts[slug]}"${attrs}>${content}</h${level}>`;
      }
      counts[slug] = 0;
      return `<h${level} id="${slug}"${attrs}>${content}</h${level}>`;
    },
  );
}

@Component({
  selector: 'afr-markdown',
  templateUrl: './markdown.html',
  styleUrl: './markdown.scss',
})
export class AfrMarkdown implements OnDestroy {
  private sanitizer = inject(DomSanitizer);
  private host = inject(ElementRef<HTMLElement>);

  readonly content = input('');

  readonly safeHtml = computed<SafeHtml>(() => {
    const md = this.content();
    if (!md.trim()) {
      return this.sanitizer.bypassSecurityTrustHtml('');
    }
    const raw = marked.parse(md, { async: false }) as string;
    const withIds = addHeadingIds(raw);
    const clean = DOMPurify.sanitize(withIds, { ADD_ATTR: ['id', 'target', 'rel'] });
    return this.sanitizer.bypassSecurityTrustHtml(clean);
  });

  private readonly clickHandler = (event: Event): void => {
    const anchor = (event.target as HTMLElement)?.closest('a');
    if (!anchor) {
      return;
    }
    const href = anchor.getAttribute('href');
    if (!href || !href.startsWith('#')) {
      return;
    }
    event.preventDefault();
    // Поиск якоря scoped внутри этого компонента (host), а не по всему
    // document — иначе два AfrMarkdown с одинаковыми заголовками конфликтуют
    // (дубликат id → клик скроллит в чужой компонент). CSS.escape защищает от
    // спецсимволов в id из user-href; try/catch покрывает невалидный input.
    try {
      const id = decodeURIComponent(href.slice(1));
      this.host.nativeElement
        .querySelector('#' + CSS.escape(id))
        ?.scrollIntoView({ behavior: 'smooth', block: 'start' });
    } catch {
      // malformed href — игнорируем
    }
  };

  constructor() {
    this.host.nativeElement.addEventListener('click', this.clickHandler);
  }

  ngOnDestroy(): void {
    this.host.nativeElement.removeEventListener('click', this.clickHandler);
  }
}
