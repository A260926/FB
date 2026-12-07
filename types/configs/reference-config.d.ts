import type { BlockToolData } from '../tools/block-tool-data';

/**
 * Describes how a Block Tool takes part in the structured clipboard protocol.
 *
 * Tools can declare fields of their saved data that contain IDs of other Blocks.
 * When several Blocks are copied, Editor.js records these declarations together with
 * stable source Block IDs. On paste, references that point to Block IDs from the copied
 * set are rebound to the newly generated IDs. References to anything outside the copied
 * set are kept untouched.
 */
export interface BlockReferenceConfig {
  /**
   * Paths (dot-notation is supported) to fields of the saved data that contain
   * IDs (or arrays of IDs) of other Blocks.
   *
   * @example ['anchorId', 'meta.linkedBlockId']
   */
  fields?: string[];

  /**
   * Plain-text representation used when the Tool is not available in the target
   * Editor instance, or when the clipboard payload produced by another Tool version
   * cannot be interpreted.
   *
   * Can be a field name of the saved data or a function that receives saved data.
   * If omitted, `data.text` is used when it is a string.
   */
  plainText?: string | ((data: BlockToolData) => string);
}

/**
 * Normalized representation used internally by Editor.js
 */
export interface NormalizedBlockReferenceConfig {
  /**
   * Declared reference field paths
   */
  fields: string[];

  /**
   * Plain-text extractor
   */
  plainText?: string | ((data: BlockToolData) => string);
}

/**
 * A Tool can declare reference fields as:
 *  - a BlockReferenceConfig object: `static get referenceConfig() { return { fields: ['ref'] } }`
 *  - an array of field paths: `static get referenceConfig() { return ['ref'] }`
 *  - a single field path: `static get referenceConfig() { return 'ref' }`
 */
export type BlockReferenceConfigInput = BlockReferenceConfig | string[] | string;

/**
 * How a single reference value was treated on paste.
 *
 *  - `internal` — pointed to a Block from the copied set, rebound to the newly generated ID
 *  - `external` — pointed outside the copied set, kept as is
 *  - `unresolved` — pointed to a Block from the copied set that could not be restored
 */
export interface BlockReferenceResolutionRef {
  /**
   * Source Block ID from the clipboard payload
   */
  sourceId: string;

  /**
   * Resolution status
   */
  status: 'internal' | 'external' | 'unresolved';

  /**
   * New Block ID for internal references
   */
  resolvedId?: string;
}

/**
 * Resolution report for one declared reference field of a pasted Block
 */
export interface BlockReferenceResolution {
  /**
   * Dot-notation path of the reference field
   */
  field: string;

  /**
   * Per-reference resolution details
   */
  refs: BlockReferenceResolutionRef[];
}

/**
 * Reference resolutions attached to the output data of a pasted Block
 */
export interface OutputBlockReferences {
  /**
   * Per-field reference resolution reports
   */
  references?: BlockReferenceResolution[];
}

/**
 * Structured clipboard protocol payload placed to the `application/x-editor-js` MIME-type.
 *
 * Version 1 kept the bare array of saved blocks for backward compatibility, so the
 * enveloped format uses a version field that cannot collide with a legacy array.
 */
export interface StructuredClipboardPayload {
  /**
   * Protocol version
   */
  version: 2;

  /**
   * Payload format discriminator
   */
  kind: 'editorjs-blocks';

  /**
   * Blocks in their copy order
   */
  blocks: StructuredClipboardBlock[];

  /**
   * IDs of the Blocks that were part of the copied set (equal to `blocks` IDs)
   */
  copiedSet: string[];
}

/**
 * One Block of the structured clipboard payload
 */
export interface StructuredClipboardBlock {
  /**
   * Stable ID of the Source Block at the moment of copying
   */
  sourceId: string;

  /**
   * Tool name
   */
  tool: string;

  /**
   * Saved Tool data
   */
  data: BlockToolData;

  /**
   * Saved Tunes data
   */
  tunes?: { [name: string]: unknown };

  /**
   * Reference field declarations provided by the source Tool
   */
  references?: {
    /**
     * Declared reference field paths
     */
    fields: string[];
  };

  /**
   * Plain text representation used for fallback
   */
  plainText?: string;
}
