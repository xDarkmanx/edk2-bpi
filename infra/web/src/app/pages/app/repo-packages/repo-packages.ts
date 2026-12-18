import { Component, OnInit, inject, signal } from '@angular/core';
import { ActivatedRoute, RouterLink } from '@angular/router';

import {
  AfrBadge,
  AfrButton,
  AfrDataTable,
  AfrDialog,
  AfrPanel,
  DialogService,
  DataRow,
  DtColDirective
} from '@afr/components';

import { PackageRow } from '../../../store/mvvm/aptly/packages/packages.model';
import { PackagesVm } from '../../../store/mvvm/aptly/packages/packages.vm';

@Component({
  selector: 'afr-repo-packages',
  imports: [
    RouterLink,
    AfrPanel,
    AfrButton,
    AfrDialog,
    AfrBadge,
    AfrDataTable,
    DtColDirective
  ],
  templateUrl: './repo-packages.html',
  styleUrl: './repo-packages.scss'
})
export class AfrRepoPackages implements OnInit {
  protected readonly vm = inject(PackagesVm);
  private readonly route = inject(ActivatedRoute);
  protected readonly dialog = inject(DialogService);

  protected readonly repo = this.route.snapshot.paramMap.get('name') ?? '';
  protected readonly pendingDelete = signal<PackageRow | null>(null);

  ngOnInit(): void {
    this.vm.load(this.repo);
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected askDelete(pkg: PackageRow): void {
    this.pendingDelete.set(pkg);
    this.dialog.open('aptly-pkg-delete');
  }

  protected confirmDelete(): void {
    const pkg = this.pendingDelete();
    this.dialog.close('aptly-pkg-delete');
    this.pendingDelete.set(null);
    if (pkg) {
      this.vm.remove(this.repo, [pkg.ref]);
    }
  }

  protected rows(): readonly DataRow<PackageRow & { [key: string]: unknown }>[] {
    return this.vm.state().items as DataRow<PackageRow & { [key: string]: unknown }>[];
  }
}
