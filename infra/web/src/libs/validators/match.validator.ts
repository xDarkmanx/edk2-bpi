import {
  AbstractControl,
  ValidatorFn,
  ValidationErrors
} from "@angular/forms";

export function matchValidator(controlName: string, checkControlName: string): ValidatorFn {
  return (controls: AbstractControl): ValidationErrors | null => {
    const control = controls.get(controlName);
    const checkControl = controls.get(checkControlName);

    if (!control || !checkControl) {
      return null;
    }

    if (control.value === checkControl.value) {
      checkControl.setErrors(null);
      return null;
    }

    const errors = { matching: true };
    checkControl.setErrors(errors);
    return errors;
  };
}
