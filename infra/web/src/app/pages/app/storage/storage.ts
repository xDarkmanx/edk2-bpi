import { Component, OnInit, inject } from '@angular/core';

import { AfrPanel } from '@afr/components';

import { SystemVm } from '../../../store/mvvm/aptly/system/system.vm';

@Component({
  selector: 'afr-storage',
  imports: [AfrPanel],
  templateUrl: './storage.html',
  styleUrl: './storage.scss'
})
export class AfrStorage implements OnInit {
  protected readonly vm = inject(SystemVm);

  ngOnInit(): void {
    this.vm.loadStorage();
    this.vm.loadVersion();
  }
}
