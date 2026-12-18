// source.creator.ts
import { Source } from "../models/source";

export type SourceCreator = new (sourceValue: string) => Source;
