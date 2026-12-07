import {BlockToolData} from '../tools';
import {BlockTuneData} from '../block-tunes/block-tune-data';
import { BlockReferenceResolution } from '../configs/reference-config';
import { BlockId } from './block-id';

/**
 * Tool's saved data
 */
export interface SavedData {
  id: BlockId;
  tool: string;
  data: BlockToolData;
  tunes?: {[name: string]: BlockTuneData};
  references?: BlockReferenceResolution[];
  time: number;
}

/**
 * Tool's data after validation
 */
export interface ValidatedData {
  id?: BlockId;
  tool?: string;
  data?: BlockToolData;
  tunes?: {[name: string]: BlockTuneData};
  references?: BlockReferenceResolution[];
  time?: number;
  isValid: boolean;
}
