import { Component, OnInit, inject, signal } from '@angular/core';
import { HttpClient } from '@angular/common/http';

import { AfrButton, AfrDialog, AfrPanel, DialogService, ToastrService } from '@afr/components';
import { environment } from '@afr/environment';

interface GpgKey {
  keyId: string;
  fingerprint: string;
  userIds: string[];
  bits: string;
  createdAt: string;
}

@Component({
  selector: 'afr-keys',
  imports: [AfrPanel, AfrButton, AfrDialog],
  templateUrl: './keys.html',
  styleUrl: './keys.scss'
})
export class AfrKeys implements OnInit {
  private readonly http = inject(HttpClient);
  private readonly toastr = inject(ToastrService);
  protected readonly dialog = inject(DialogService);

  protected readonly busy = signal(false);
  protected readonly armor = signal('');
  protected readonly keyserver = signal('hkp://keyserver.ubuntu.com:80');
  protected readonly keyIds = signal('');

  // Ключи подписи (секретные, keyring aptly)
  protected readonly gpgKeys = signal<GpgKey[]>([]);
  protected readonly gpgLoading = signal(false);
  protected readonly gpgBusy = signal(false);
  protected readonly pendingDelete = signal<GpgKey | null>(null);
  protected readonly exported = signal('');

  // Форма генерации
  protected readonly genName = signal('netrix repository');
  protected readonly genEmail = signal('repo@netrix.local');
  protected readonly genComment = signal('');
  protected readonly genPass = signal('');
  protected readonly genBits = signal('4096');

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement | HTMLTextAreaElement | HTMLSelectElement).value;
  }

  ngOnInit(): void {
    this.loadGpg();
  }

  // ── Ключи подписи ────────────────────────────────────────────

  protected loadGpg(): void {
    this.gpgLoading.set(true);
    this.http.get<{ keys: GpgKey[] }>(`${environment.api}/auth/gpg/keys`).subscribe({
      next: (r) => {
        this.gpgKeys.set(r.keys ?? []);
        this.gpgLoading.set(false);
      },
      error: () => {
        this.toastr.error('Ошибка', 'Не удалось получить ключи подписи');
        this.gpgLoading.set(false);
      }
    });
  }

  protected openGen(): void {
    this.dialog.open('gpg-gen');
  }

  protected submitGen(): void {
    const name = this.genName().trim();
    const email = this.genEmail().trim();
    if (!name || !email.includes('@')) {
      this.toastr.warning('Проверь поля', 'Имя и корректный email обязательны');
      return;
    }
    this.gpgBusy.set(true);
    this.http.post(`${environment.api}/auth/gpg/generate`, {
      name: name,
      email: email,
      comment: this.genComment().trim(),
      passphrase: this.genPass(),
      bits: Number(this.genBits())
    }).subscribe({
      next: () => {
        this.gpgBusy.set(false);
        this.dialog.close('gpg-gen');
        this.toastr.success('Ключи', 'Ключ подписи сгенерирован');
        this.loadGpg();
      },
      error: () => {
        this.gpgBusy.set(false);
        this.toastr.error('Ошибка', 'gpg не смог создать ключ');
      }
    });
  }

  protected openExport(k: GpgKey): void {
    this.http.get<{ armor: string }>(`${environment.api}/auth/gpg/keys/${k.fingerprint}/export`)
      .subscribe({
        next: (r) => {
          this.exported.set(r.armor);
          this.dialog.open('gpg-export');
        },
        error: () => this.toastr.error('Ошибка', 'Не удалось экспортировать ключ')
      });
  }

  protected copyExport(): void {
    void navigator.clipboard.writeText(this.exported()).then(
      () => this.toastr.success('Буфер', 'Публичный ключ скопирован')
    );
  }

  protected askDelete(k: GpgKey): void {
    this.pendingDelete.set(k);
    this.dialog.open('gpg-del');
  }

  protected confirmDelete(): void {
    const k = this.pendingDelete();
    this.dialog.close('gpg-del');
    this.pendingDelete.set(null);
    if (!k) {
      return;
    }
    this.http.delete(`${environment.api}/auth/gpg/keys/${k.fingerprint}`).subscribe({
      next: () => {
        this.toastr.success('Ключи', `Ключ ${k.keyId} удалён`);
        this.loadGpg();
      },
      error: () => this.toastr.error('Ошибка', 'Не удалось удалить ключ (ключ с паролем?)')
    });
  }

  // ── Публичные ключи для зеркал ───────────────────────────────

  protected addArmored(): void {
    const text = this.armor().trim();
    if (!text.includes('BEGIN PGP')) {
      this.toastr.error('Формат', 'Ожидаю ASCII-armored блок (-----BEGIN PGP…)');
      return;
    }
    this.busy.set(true);
    this.http.post(`${environment.api}/gpg/key`, { GpgKeyArmor: text }).subscribe({
      next: () => {
        this.toastr.success('Ключи', 'Публичный ключ добавлен в keyring aptly');
        this.armor.set('');
        this.busy.set(false);
      },
      error: () => {
        this.toastr.error('Ошибка', 'aptly не принял ключ');
        this.busy.set(false);
      }
    });
  }

  protected addFromKeyserver(): void {
    const ids = this.keyIds().trim();
    if (!ids) {
      return;
    }
    this.busy.set(true);
    this.http.post(`${environment.api}/gpg/key`, {
      Keyserver: this.keyserver().trim(),
      GpgKeyID: ids
    }).subscribe({
      next: () => {
        this.toastr.success('Ключи', `Загружено с keyserver: ${ids}`);
        this.keyIds.set('');
        this.busy.set(false);
      },
      error: () => {
        this.toastr.error('Ошибка', 'Не удалось скачать с keyserver');
        this.busy.set(false);
      }
    });
  }
}
