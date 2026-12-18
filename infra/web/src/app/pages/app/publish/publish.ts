import { Component, OnInit, inject, signal } from '@angular/core';
import { NonNullableFormBuilder, ReactiveFormsModule, Validators } from '@angular/forms';

import {
  AfrBadge,
  AfrButton,
  AfrDataTable,
  AfrDialog,
  AfrInput,
  AfrPanel,
  DialogService,
  DataRow,
  DtColDirective
} from '@afr/components';

import { PublishEndpoint } from '../../../store/mvvm/aptly/publish/publish.model';
import { PublishVm } from '../../../store/mvvm/aptly/publish/publish.vm';
import { SnapshotsVm } from '../../../store/mvvm/aptly/snapshots/snapshots.vm';

@Component({
  selector: 'afr-publish',
  imports: [
    ReactiveFormsModule,
    AfrPanel,
    AfrButton,
    AfrInput,
    AfrDialog,
    AfrBadge,
    AfrDataTable,
    DtColDirective
  ],
  templateUrl: './publish.html',
  styleUrl: './publish.scss'
})
export class AfrPublish implements OnInit {
  protected readonly vm = inject(PublishVm);
  protected readonly snapshotsVm = inject(SnapshotsVm);
  protected readonly dialog = inject(DialogService);
  private readonly fb = inject(NonNullableFormBuilder);

  protected readonly pendingDelete = signal<PublishEndpoint | null>(null);
  protected readonly switchTarget = signal<PublishEndpoint | null>(null);
  protected readonly publishSnapChoice = signal('');
  protected readonly switchSnapChoice = signal('');
  protected readonly pubSign = signal(false);

  protected readonly form = this.fb.group({
    Distribution: ['trixie', Validators.required],
    Component: ['main', Validators.required],
    Architectures: ['amd64', Validators.required]
  });

  ngOnInit(): void {
    this.vm.load();
    this.snapshotsVm.load();
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected openPublish(): void {
    this.publishSnapChoice.set(this.snapshotsVm.state().items[0]?.Name ?? '');
    this.form.reset({ Distribution: 'trixie', Component: 'main', Architectures: 'amd64' });
    this.pubSign.set(false);
    this.dialog.open('aptly-pub-form');
  }

  protected onPublishSnapChange(evt: Event): void {
    this.publishSnapChoice.set((evt.target as HTMLSelectElement).value);
  }

  protected submitPublish(): void {
    if (this.form.invalid || !this.publishSnapChoice()) {
      return;
    }
    const { Distribution, Component, Architectures } = this.form.getRawValue();
    this.vm.publishSnapshot(
      this.publishSnapChoice(),
      Distribution,
      Component,
      Architectures.split(/[,\s]+/).filter(Boolean),
      this.pubSign(),
      () => this.dialog.close('aptly-pub-form')
    );
  }

  protected openSwitch(ep: PublishEndpoint): void {
    this.switchTarget.set(ep);
    this.switchSnapChoice.set(this.snapshotsVm.state().items[0]?.Name ?? '');
    this.dialog.open('aptly-pub-switch');
  }

  protected onSwitchSnapChange(evt: Event): void {
    this.switchSnapChoice.set((evt.target as HTMLSelectElement).value);
  }

  protected submitSwitch(): void {
    const ep = this.switchTarget();
    const snap = this.switchSnapChoice();
    this.dialog.close('aptly-pub-switch');
    this.switchTarget.set(null);
    if (ep && snap) {
      this.vm.switch(ep.Prefix, ep.Distribution, snap, ep.Sources[0]?.Component ?? 'main', () => undefined);
    }
  }

  protected askDelete(ep: PublishEndpoint): void {
    this.pendingDelete.set(ep);
    this.dialog.open('aptly-pub-delete');
  }

  protected confirmDelete(): void {
    const ep = this.pendingDelete();
    this.dialog.close('aptly-pub-delete');
    this.pendingDelete.set(null);
    if (ep) {
      this.vm.drop(ep.Prefix, ep.Distribution);
    }
  }

  protected rows(): readonly DataRow<PublishEndpoint & { [key: string]: unknown }>[] {
    return this.vm.state().items as DataRow<PublishEndpoint & { [key: string]: unknown }>[];
  }
}
