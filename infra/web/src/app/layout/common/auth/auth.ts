import { Component } from '@angular/core';
import { RouterOutlet } from '@angular/router';

/**
 * Контейнер зоны /auth: страницы (login/panel/forgot) сами несут
 * полноэкранный дизайн — здесь только router-outlet.
 */
@Component({
  selector: 'afr-layout-auth',
  imports: [
    RouterOutlet,
  ],
  templateUrl: './auth.html',
  styleUrl: './auth.scss'
})
export class AfrLayoutAuth {}
