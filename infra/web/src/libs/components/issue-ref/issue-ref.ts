import { Component, computed, input } from '@angular/core';
import { RouterLink } from '@angular/router';

interface RefSegment {
  text: string;
  issueRef?: number;
}

const refRe = /(?:^|\s)(#[1-9][0-9]*)/g;

function parseSegments(text: string): RefSegment[] {
  const segments: RefSegment[] = [];
  let last = 0;
  let m: RegExpExecArray | null;
  refRe.lastIndex = 0;

  while ((m = refRe.exec(text)) !== null) {
    const refStart = m.index + (m[0].length - m[1].length);
    if (refStart > last) {
      const t = text.slice(last, refStart).trim();
      if (t) segments.push({ text: t });
    }
    segments.push({ text: m[1], issueRef: parseInt(m[1].slice(1), 10) });
    last = refStart + m[1].length;
  }
  if (last < text.length) {
    const t = text.slice(last).trim();
    if (t) segments.push({ text: t });
  }
  return segments;
}

@Component({
  selector: 'afr-issue-ref',
  imports: [RouterLink],
  templateUrl: './issue-ref.html',
  styleUrl: './issue-ref.scss',
})
export class AfrIssueRef {
  readonly text = input.required<string>();
  readonly owner = input.required<string>();
  readonly repo = input.required<string>();

  readonly segments = computed<RefSegment[]>(() => parseSegments(this.text()));

  issueLink(n: number): unknown[] {
    return ['/', this.owner(), this.repo(), 'issues', n];
  }
}
