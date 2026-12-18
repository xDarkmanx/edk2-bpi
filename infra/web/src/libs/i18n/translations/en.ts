// Типы i18n (словарь перенесён в чанки-владельцы */i18n.ts, co-location).
export type Lang = 'en' | 'ru';

export interface PluralForms { one?: string; few?: string; many?: string; other: string; [form: string]: string | undefined }
export type TranslationValue = string | PluralForms;
export interface TranslationDict { [key: string]: TranslationValue }
