import {
  AbstractControl,
  ValidatorFn,
  ValidationErrors
} from "@angular/forms";

export function emailValidator(): ValidatorFn {
  return (control: AbstractControl): ValidationErrors | null => {
    const emailRegex = /^(([^<>()[\]\\.,;:\s@"]+(\.[^<>()[\]\\.,;:\s@"]+)*)|(".+"))@((\[[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}\])|(([a-zA-Z\-0-9]+\.)+[a-zA-Z]{2,}))$/;

    const value = control.value?.trim();

    if (!value) {
      return null;
    }

    return emailRegex.test(value.toLowerCase()) ? null : { invalidEmail: true };
  };
}
