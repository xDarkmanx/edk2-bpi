import { Component, OnInit, inject, signal } from '@angular/core';
import { Router } from '@angular/router';
import { NonNullableFormBuilder, ReactiveFormsModule, Validators } from '@angular/forms';

import { FontAwesomeModule } from '@fortawesome/angular-fontawesome';

import { AfrButton, AfrDialog, AfrInput, AfrPanel, DialogService } from '@afr/components';

import { AptlyRepo } from '../../../store/mvvm/aptly/repos/repos.model';
import { ReposVm } from '../../../store/mvvm/aptly/repos/repos.vm';

@Component({
  selector: 'afr-repos',
  imports: [
    ReactiveFormsModule,
    FontAwesomeModule,
    AfrPanel,
    AfrButton,
    AfrInput,
    AfrDialog
  ],
  templateUrl: './repos.html',
  styleUrl: './repos.scss'
})
export class AfrRepos implements OnInit {
  protected readonly vm = inject(ReposVm);
  protected readonly dialog = inject(DialogService);
  private readonly router = inject(Router);
  private readonly fb = inject(NonNullableFormBuilder);

  protected readonly pendingDelete = signal<AptlyRepo | null>(null);

  protected readonly form = this.fb.group({
    Name: ['', [Validators.required, Validators.pattern(/^[a-zA-Z0-9][a-zA-Z0-9._+-]*$/)]],
    Comment: [''],
    DefaultDistribution: ['trixie'],
    DefaultComponent: ['main']
  });

  ngOnInit(): void {
    this.vm.load();
  }

  protected inputValue(evt: Event): string {
    return (evt.target as HTMLInputElement).value;
  }

  protected open(name: string): void {
    void this.router.navigate(['/app/repos', name]);
  }

  protected openCreate(): void {
    this.form.reset({ Name: '', Comment: '', DefaultDistribution: 'trixie', DefaultComponent: 'main' });
    this.dialog.open('aptly-repo-form');
  }

  protected submitCreate(): void {
    if (this.form.invalid) {
      this.form.markAllAsTouched();
      return;
    }
    const repo = this.form.getRawValue();
    this.vm.create(
      { ...repo, Comment: repo.Comment ?? '' },
      () => this.dialog.close('aptly-repo-form')
    );
  }

  protected askDelete(repo: AptlyRepo): void {
    this.pendingDelete.set(repo);
    this.dialog.open('aptly-repo-delete');
  }

  protected confirmDelete(): void {
    const repo = this.pendingDelete();
    this.dialog.close('aptly-repo-delete');
    this.pendingDelete.set(null);
    if (repo) {
      this.vm.remove(repo.Name);
    }
  }
}
