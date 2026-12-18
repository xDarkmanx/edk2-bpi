export interface BaseData {
  [key: string]: unknown;
}

export interface SelectOptions extends BaseData {
  selected?: boolean;
  disabled?: boolean;
}

export interface SelectOptionsCtx<T = SelectOptions> {
  $implict: T;
  index: number;
  selected: boolean;
  disabled: boolean;
}
