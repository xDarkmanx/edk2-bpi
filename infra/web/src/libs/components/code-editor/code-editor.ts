import {
  AfterViewInit,
  Component,
  ElementRef,
  OnDestroy,
  effect,
  input,
  output,
  signal,
  untracked,
  viewChild,
} from '@angular/core';
import { basicSetup } from 'codemirror';
import { EditorView } from '@codemirror/view';
import { EditorState } from '@codemirror/state';
import type { Extension } from '@codemirror/state';
import { StreamLanguage } from '@codemirror/language';
import { markdown } from '@codemirror/lang-markdown';
import { javascript } from '@codemirror/lang-javascript';
import { python } from '@codemirror/lang-python';
import { json } from '@codemirror/lang-json';
import { yaml } from '@codemirror/lang-yaml';
import { html } from '@codemirror/lang-html';
import { css } from '@codemirror/lang-css';
import { shell } from '@codemirror/legacy-modes/mode/shell';

export type EditorLanguage =
  | 'markdown'
  | 'javascript'
  | 'typescript'
  | 'python'
  | 'json'
  | 'yaml'
  | 'html'
  | 'css'
  | 'go'
  | 'shell'
  | 'text';

const EXT_MAP: { [key: string]: EditorLanguage } = {
  md: 'markdown', markdown: 'markdown',
  js: 'javascript', mjs: 'javascript', cjs: 'javascript', jsx: 'javascript',
  ts: 'typescript', tsx: 'typescript',
  go: 'go',
  py: 'python',
  json: 'json',
  yml: 'yaml', yaml: 'yaml',
  html: 'html', htm: 'html', xml: 'html',
  css: 'css', scss: 'css',
  sh: 'shell', bash: 'shell', zsh: 'shell',
};

export function langByFilename(filename: string): EditorLanguage {
  const dot = filename.lastIndexOf('.');
  if (dot < 0) return 'text';
  return EXT_MAP[filename.slice(dot + 1).toLowerCase()] ?? 'text';
}

function langExtension(lang: EditorLanguage): Extension {
  switch (lang) {
    case 'markdown': return markdown();
    case 'javascript': return javascript();
    case 'typescript': return javascript({ typescript: true, jsx: true });
    case 'python': return python();
    case 'json': return json();
    case 'yaml': return yaml();
    case 'html': return html();
    case 'css': return css();
    case 'go': return javascript({ typescript: false }); // placeholder until @codemirror/lang-go
    case 'shell': return StreamLanguage.define(shell);
    default: return [];
  }
}

@Component({
  selector: 'afr-code-editor',
  imports: [],
  templateUrl: './code-editor.html',
  styleUrl: './code-editor.scss',
})
export class AfrCodeEditor implements AfterViewInit, OnDestroy {
  readonly language = input<EditorLanguage>('text');
  readonly readOnly = input(false);
  readonly lineWrapping = input(false);
  readonly placeholder = input('');
  readonly model = input<string>('');
  readonly modelChange = output<string>();

  protected readonly ready = signal(false);
  private readonly hostRef = viewChild.required<ElementRef<HTMLElement>>('host');
  private view?: EditorView;
  private guard = false;

  constructor() {
    effect(() => {
      const val = this.model();
      if (this.view && !this.guard) {
        this.guard = true;
        untracked(() => {
          const cur = this.view!.state.doc.toString();
          if (cur !== val) {
            this.view!.dispatch({
              changes: { from: 0, to: cur.length, insert: val },
            });
          }
        });
        this.guard = false;
      }
    });
  }

  ngAfterViewInit(): void {
    const extensions: Extension[] = [
      basicSetup,
      langExtension(this.language()),
      EditorView.editable.of(!this.readOnly()),
      EditorState.readOnly.of(this.readOnly()),
      EditorView.updateListener.of(update => {
        if (update.docChanged && !this.guard) {
          this.guard = true;
          untracked(() => this.modelChange.emit(update.state.doc.toString()));
          this.guard = false;
        }
      }),
    ];

    if (this.lineWrapping()) {
      extensions.push(EditorView.lineWrapping);
    }

    this.view = new EditorView({
      doc: this.model(),
      extensions: extensions,
      parent: this.hostRef().nativeElement,
    });
    this.ready.set(true);
  }

  ngOnDestroy(): void {
    this.view?.destroy();
  }
}
