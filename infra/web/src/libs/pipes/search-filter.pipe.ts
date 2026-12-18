import { Pipe, Injectable, PipeTransform } from "@angular/core";

@Injectable({
  providedIn: 'root'
})
@Pipe({
  name: 'searchFilter',
  pure: true,
})
export class SearchFilter implements PipeTransform {
  transform<T extends { [key: string]: unknown }>(
    items: readonly T[] | null | undefined,
    term: string,
    excludes: readonly string[] = []
  ): T[] {
    if (!items) {
      return [];
    }

    if (!term) {
      return [ ...items ];
    }

    return SearchFilter.filter(items, term, excludes);
  }

  static filter<T extends { [key: string]: unknown }>(
    items: readonly T[],
    term: string,
    excludes: readonly string[]
  ): T[] {
    const toCompare = term.toLowerCase();

    function checkInside(item: unknown, term: string): boolean {
      if (typeof item === "string") {
        return item.toLowerCase().includes(toCompare);
      }

      if (typeof item !== "object" || item === null) {
        return false;
      }

      for (const property in item) {
        if (excludes.includes(property)) {
          continue;
        }

        const value = (item as { [key: string]: unknown })[property];

        if (value === null || value === undefined) {
          continue;
        }

        if (typeof value === "object") {
          if (checkInside(value, term)) {
            return true;
          }
        } else {
          const stringValue = String(value);
          if (stringValue.toLowerCase().includes(toCompare)) {
            return true;
          }
        }
      }

      return false;
    }

    return items.filter((item) => checkInside(item, term));
  }
}
