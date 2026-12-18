import { Component, OnInit, inject, signal } from '@angular/core';
import { DatePipe } from '@angular/common';
import { NonNullableFormBuilder, ReactiveFormsModule, Validators } from '@angular/forms';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { AfrButton, AfrDialog, AfrInput, AfrPanel, DialogService } from '@afr/components';

import { ReposVm } from '../../../store/mvvm/aptly/repos/repos.vm';
import { Snapshot } from '../../../store/mvvm/aptly/snapshots/snapshots.model';
import { SnapshotsVm } from '../../../store/mvvm/aptly/snapshots/snapshots.vm';

@Component({
  selector: 'afr-snapshots',
  imports: [
    DatePipe,
    ReactiveFormsModule,
    FontAwesomeModule,
    AfrPanel,
    AfrButton,
    AfrInput,
    AfrDialog
  ],
  templateUrl: './snapshots.html',
  styleUrl: './snapshots.scss'
})
export class AfrSnapshots implements OnInit {
  protected readonly vm = inject(SnapshotsVm);
  protected readonly reposVm = inject(ReposVm);
  protected readonly dialog = inject(DialogService);
  private readonly fb = inject(NonNullableFormBuilder);

  protected readonly pendingDelete = signal<Snapshot | null>(null);
  protected readonly repoChoice = signal('');

  protected readonly form = this.fb.group({
    Name: ['', [Validators.required, Validators.pattern(/^[a-zA-Z0-9][a-zA-Z0-9._+-]*$/)]],
    Description: ['']
  });

  ngOnInit(): void {
    this.vm.load();
    this.reposVm.load();
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected stamp(): string {
    const d = new Date();
    const p = (n: number): string => String(n).padStart(2, '0');
    return `${d.getFullYear()}${p(d.getMonth() + 1)}${p(d.getDate())}-${p(d.getHours())}${p(d.getMinutes())}`;
  }

  protected openCreate(): void {
    const repo = this.repoChoice() || this.reposVm.state().items[0]?.Name || '';
    this.repoChoice.set(repo);
    this.form.reset({ Name: repo ? `${repo}-${this.stamp()}` : '', Description: '' });
    this.dialog.open('aptly-snap-form');
  }

  protected onRepoChange(evt: Event): void {
    const repo = (evt.target as HTMLSelectElement).value;
    this.repoChoice.set(repo);
    this.form.controls.Name.setValue(repo ? `${repo}-${this.stamp()}` : '');
  }

  protected submitCreate(): void {
    if (this.form.invalid) {
      this.form.markAllAsTouched();
      return;
    }
    const { Name, Description } = this.form.getRawValue();
    this.vm.createFromRepo(
      this.repoChoice(),
      Name,
      Description ?? '',
      () => this.dialog.close('aptly-snap-form')
    );
  }

  protected askDelete(snap: Snapshot): void {
    this.pendingDelete.set(snap);
    this.dialog.open('aptly-snap-delete');
  }

  protected confirmDelete(): void {
    const snap = this.pendingDelete();
    this.dialog.close('aptly-snap-delete');
    this.pendingDelete.set(null);
    if (snap) {
      this.vm.remove(snap.Name);
    }
  }
}
