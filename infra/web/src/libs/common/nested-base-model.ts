// nested-base-model.ts
import { BaseModel } from './base-model';

export type NestedBaseModel<
  IDFieldName extends string = 'id',
  IDType extends string | number = number
> = BaseModel<IDFieldName, IDType> & {
  readonly lkey: number;
  readonly rkey: number;
  readonly lvl: number;
};

export type NestedNodeItem<
  T extends NestedBaseModel = NestedBaseModel,
  IDFieldName extends string = 'id',
  IDType extends string | number = number
> = T & {
  children?: NestedNodeItem<T, IDFieldName, IDType>[];
  layoutX?: number;
  layoutY?: number;
  subtreeWidth?: number;
  pixelX?: number;
  pixelY?: number;
};
