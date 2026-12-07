import type { BlockReferenceResolution } from '../../../types/configs/reference-config';

/**
 * Fired when a structured paste inserted a Block whose internal references could not be fully resolved
 */
export const PasteReferencesUnresolved = 'paste references unresolved';

/**
 * Payload of the `paste references unresolved` Editor event
 */
export interface PasteReferencesUnresolvedPayload {
  /**
   * Block id of the referencing Block
   */
  blockId: string;

  /**
   * Per-field reference resolution reports
   */
  resolutions: BlockReferenceResolution[];
}
