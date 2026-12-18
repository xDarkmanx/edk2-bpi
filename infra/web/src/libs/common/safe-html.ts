import { DomSanitizer, SafeHtml } from '@angular/platform-browser';
import DOMPurify from 'dompurify';

/**
 * sanitizeHtml — единая точка рендера недоверенного HTML (wiki MD→HTML,
 * highlight.js подсветка и т.п.). Сначала чистит DOMPurify (удаляет <script>,
 * on*, javascript:/data: и мутации), затем оборачивает в SafeHtml через
 * bypassSecurityTrustHtml — это безопасно, т.к. контент уже продезинфицирован.
 *
 * Defence-in-depth: бэкенд wiki уже санитизирует (bluemonday UGCPolicy), но
 * клиент не должен доверять слепо. ВСЕ биндинги непроверенного HTML в [innerHTML]
 * идут только через эту функцию — никаких голых bypassSecurityTrustHtml.
 */
export function sanitizeHtml(sanitizer: DomSanitizer, html: string): SafeHtml {
  return sanitizer.bypassSecurityTrustHtml(DOMPurify.sanitize(html ?? ''));
}
