import {
  FormControl,
  ValidationErrors
} from "@angular/forms";

export function DaDataValidator<T>(val: T) {
  return (c: FormControl<T | null>): ValidationErrors | null => {
    if (c.value === val) {
      return null;
    }

    return {
      rangeError: {
        given: c.value,
        expected: val
      }
    };
  };
}
