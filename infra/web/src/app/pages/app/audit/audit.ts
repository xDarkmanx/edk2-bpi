import { Component, OnInit, inject } from '@angular/core';
import { DatePipe } from '@angular/common';

import {
  AfrBadge,
  AfrButton,
  AfrDataTable,
  AfrPanel,
  DataRow,
  DtColDirective
} from '@afr/components';

import { AuditEntry } from '../../../store/mvvm/aptly/audit/audit.proxy';
import { AuditVm } from '../../../store/mvvm/aptly/audit/audit.vm';

@Component({
  selector: 'afr-audit',
  imports: [
    DatePipe,
    AfrPanel,
    AfrButton,
    AfrBadge,
    AfrDataTable,
    DtColDirective
  ],
  templateUrl: './audit.html',
  styleUrl: './audit.scss'
})
export class AfrAudit implements OnInit {
  protected readonly vm = inject(AuditVm);

  ngOnInit(): void {
    this.vm.load();
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected statusVariant(status: number): 'success' | 'warning' | 'danger' {
    if (status >= 500) {
      return 'danger';
    }
    return status >= 400 ? 'warning' : 'success';
  }

  protected rows(): readonly DataRow<AuditEntry & { [key: string]: unknown }>[] {
    return this.vm.state().items as DataRow<AuditEntry & { [key: string]: unknown }>[];
  }
}
