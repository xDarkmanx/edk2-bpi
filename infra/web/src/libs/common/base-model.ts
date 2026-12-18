/**
 * Base type for any model with ID
 * ID field name can be customized (id, user_id, project_id, etc.)
 * Examples:
 * - BaseModel<'id', number> → { readonly id: number }
 * - BaseModel<'cp_id', number> → { readonly cp_id: number }
 * - BaseModel<'cm_id', number> → { readonly cm_id: number }
 */
export type BaseModel<
  IDFieldName extends string = 'id',
  IDType extends string | number = string | number
> = {
  readonly [K in IDFieldName]: IDType;
} & {
  [key: string]: unknown;
};

/**
 * Base model for WebSocket envelopes
 * Allows customizing the routing key name (event, channel, topic, etc.)
 */
export type WsBaseModel<
  WsEventName extends string = 'event',
> = {
  readonly [K in WsEventName]: string;
} & {
  [key: string]: unknown;
};
