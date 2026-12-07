import type { BlockToolData } from '../../../types';
import type {
  BlockReferenceConfigInput,
  BlockReferenceResolution,
  BlockReferenceResolutionRef,
  NormalizedBlockReferenceConfig
} from '../../../types/configs/reference-config';
import type { SavedData } from '../../../types/data-formats';
import * as _ from '../utils';

/**
 * Legacy payload entry format: an array of saved blocks.
 */
interface LegacyClipboardBlock {
  id?: string;
  tool: string;
  data: BlockToolData;
  tunes?: { [name: string]: unknown };
}

/**
 * Entry of the structured clipboard payload.
 */
export interface ClipboardPayloadBlock extends LegacyClipboardBlock {
  /**
   * Stable ID of the source Block. Absent for payloads created by older Editor.js versions.
   */
  sourceId?: string;

  /**
   * Declared reference fields of the source Tool
   */
  references?: {
    fields: string[];
  };

  /**
   * Plain-text representation provided by the source Tool
   */
  plainText?: string;
}

/**
 * Parsed clipboard payload
 */
export interface ClipboardPayload {
  /**
   * Blocks in copy order
   */
  blocks: ClipboardPayloadBlock[];

  /**
   * True if payload contains structured (version 2) entries
   */
  structured: boolean;
}

/**
 * Result of normalizing a Tool reference config
 */
export interface PreparedReferenceConfig {
  /**
   * Declared reference field paths
   */
  fields: string[];
}

/**
 * Normalizes a Tool-provided reference config.
 *
 * @param rawConfig - value of the static `referenceConfig` property
 */
export function normalizeReferenceConfig(rawConfig: BlockReferenceConfigInput | undefined): PreparedReferenceConfig {
  if (rawConfig === undefined || rawConfig === null) {
    return { fields: [] };
  }

  if (Array.isArray(rawConfig)) {
    return {
      fields: rawConfig.filter((field) => _.isString(field)) as string[],
    };
  }

  if (_.isString(rawConfig)) {
    return { fields: [ rawConfig as string ] };
  }

  if (_.isObject(rawConfig)) {
    const fields = (rawConfig as { fields?: unknown }).fields;

    if (Array.isArray(fields)) {
      return {
        fields: fields.filter((field) => _.isString(field)) as string[],
      };
    }
  }

  return { fields: [] };
}

/**
 * Parses `application/x-editor-js` clipboard data.
 *
 * Accepts both:
 *  - the legacy format: an array of saved blocks
 *  - the structured format: an array of blocks with `sourceId` and `references`
 *  - the enveloped structured format for forward compatibility
 *
 * Returns null when the whole payload fails validation. The caller should
 * treat such clipboard as a regular text/HTML paste.
 *
 * @param raw - clipboard data string
 */
export function parseClipboardPayload(raw: string): ClipboardPayload | null {
  let parsed: unknown;

  try {
    parsed = JSON.parse(raw);
  } catch (e) {
    return null;
  }

  let blocksRaw: unknown;

  if (Array.isArray(parsed)) {
    blocksRaw = parsed;
  } else if (_.isObject(parsed) && Array.isArray((parsed as { blocks?: unknown }).blocks)) {
    /**
     * Enveloped format produced by future versions of the protocol
     */
    blocksRaw = (parsed as { blocks: unknown[] }).blocks;
  } else {
    return null;
  }

  const blocks = blocksRaw as unknown[];
  const payloadBlocks: ClipboardPayloadBlock[] = [];
  const seenSourceIds = new Set<string>();
  let structured = false;

  for (const blockRaw of blocks) {
    if (!_.isObject(blockRaw)) {
      return null;
    }

    const block = blockRaw as Record<string, unknown>;

    if (!_.isString(block.tool)) {
      return null;
    }

    if (block.data !== undefined && !_.isObject(block.data)) {
      return null;
    }

    let sourceId: string | undefined;

    if (block.sourceId !== undefined) {
      if (!_.isString(block.sourceId)) {
        return null;
      }

      sourceId = block.sourceId as string;
      structured = true;
    } else if (_.isString(block.id)) {
      /**
       * Legacy payloads kept the block id in the `id` field
       */
      sourceId = block.id as string;
    }

    if (sourceId !== undefined) {
      if (seenSourceIds.has(sourceId)) {
        /**
         * Duplicated source ids make internal reference resolution ambiguous
         */
        return null;
      }

      seenSourceIds.add(sourceId);
    }

    let references: ClipboardPayloadBlock['references'];

    if (block.references !== undefined) {
      if (!_.isObject(block.references)) {
        return null;
      }

      const fields = (block.references as { fields?: unknown }).fields;

      if (fields !== undefined && !Array.isArray(fields)) {
        return null;
      }

      if (Array.isArray(fields) && fields.some((field) => !_.isString(field))) {
        return null;
      }

      references = {
        fields: (fields as string[] | undefined) ?? [],
      };
      structured = true;
    }

    if (block.plainText !== undefined && !_.isString(block.plainText)) {
      return null;
    }

    if (block.tunes !== undefined && !_.isObject(block.tunes)) {
      return null;
    }

    payloadBlocks.push({
      id: _.isString(block.id) ? block.id as string : undefined,
      sourceId,
      tool: block.tool as string,
      data: (block.data as BlockToolData | undefined) ?? {},
      tunes: block.tunes as { [name: string]: unknown } | undefined,
      references,
      plainText: block.plainText as string | undefined,
    });
  }

  return {
    blocks: payloadBlocks,
    structured,
  };
}

/**
 * Reads a nested value by dot-notation path
 *
 * @param data - object to read from
 * @param path - dot-notation path
 */
export function getValueByPath(data: BlockToolData, path: string): unknown {
  return path.split('.').reduce<unknown>((current, key) => {
    if (!_.isObject(current)) {
      return undefined;
    }

    return (current as Record<string, unknown>)[key];
  }, data);
}

/**
 * Writes a nested value by dot-notation path.
 * Object is mutated in place.
 *
 * @param data - object to update
 * @param path - dot-notation path
 * @param value - value to set
 */
export function setValueByPath(data: BlockToolData, path: string, value: unknown): void {
  const keys = path.split('.');
  let current: Record<string, unknown> = data as Record<string, unknown>;

  keys.forEach((key, index) => {
    if (index === keys.length - 1) {
      current[key] = value;

      return;
    }

    if (!_.isObject(current[key])) {
      current[key] = {};
    }

    current = current[key] as Record<string, unknown>;
  });
}

/**
 * Returns reference ids stored in a value.
 * Supports a single id and arrays of ids.
 *
 * @param value - field value
 */
function getReferenceIds(value: unknown): string[] {
  if (_.isString(value)) {
    return (value as string).trim() === '' ? [] : [ value as string ];
  }

  if (Array.isArray(value)) {
    return value.filter((item) => _.isString(item) && (item as string).trim() !== '') as string[];
  }

  return [];
}

/**
 * Checks that two sets of reference field paths are equal
 *
 * @param first - first set
 * @param second - second set
 */
export function areReferenceFieldsCompatible(first: string[], second: string[]): boolean {
  if (first.length !== second.length) {
    return false;
  }

  const sortedFirst = [ ...first ].sort();
  const sortedSecond = [ ...second ].sort();

  return sortedFirst.every((field, index) => field === sortedSecond[index]);
}

/**
 * Options for rebinding references on paste
 */
export interface ReferenceRebindOptions {
  /**
   * Map of source ids to newly generated ids.
   * Contains every source id of the copied set, including blocks that were degraded to plain text.
   */
  newIdBySourceId: Map<string, string>;

  /**
   * All source ids that were part of the copied set
   */
  copiedSourceIds: Set<string>;

  /**
   * Source ids of blocks that were degraded to plain text because their Tool is unavailable
   * or its payload is incompatible with the current Tool version
   */
  degradedSourceIds: Set<string>;
}

/**
 * Replaces references to source blocks from the copied set with their new ids.
 *
 * References to blocks outside the copied set are kept untouched — they stay
 * external and Editor.js never tries to re-connect them to blocks currently
 * rendered on the page.
 *
 * When a reference points to a Block from the copied set that was degraded to
 * plain text, the reference is rebound to the new Block id, but it is reported
 * as `unresolved` so the referencing Block can display an explicit state.
 *
 * @param data - saved data to update (will not be mutated)
 * @param fields - declared reference field paths
 * @param options - rebinding options
 */
export function rebindReferences(
  data: BlockToolData,
  fields: string[],
  options: ReferenceRebindOptions
): { data: BlockToolData; resolutions: BlockReferenceResolution[] } {
  if (fields.length === 0) {
    return { data, resolutions: [] };
  }

  const { newIdBySourceId, copiedSourceIds, degradedSourceIds } = options;
  const clonedData = cloneData(data);
  const resolutions: BlockReferenceResolution[] = [];

  fields.forEach((field) => {
    const value = getValueByPath(clonedData, field);
    const ids = getReferenceIds(value);

    if (ids.length === 0) {
      return;
    }

    const refs = ids.map<BlockReferenceResolutionRef>((sourceId) => {
      if (newIdBySourceId.has(sourceId)) {
        if (degradedSourceIds.has(sourceId)) {
          /**
           * The target was a part of the copied set but its Tool is unavailable.
           * It is restored as plain text, so the reference cannot be resolved semantically.
           */
          return {
            sourceId,
            status: 'unresolved',
            resolvedId: newIdBySourceId.get(sourceId),
          };
        }

        return {
          sourceId,
          status: 'internal',
          resolvedId: newIdBySourceId.get(sourceId),
        };
      }

      if (copiedSourceIds.has(sourceId)) {
        /**
         * The target was a part of the copied set but has not been restored
         */
        return {
          sourceId,
          status: 'unresolved',
        };
      }

      /**
       * External reference — keep the original id
       */
      return {
        sourceId,
        status: 'external',
      };
    });

    const resolvedIds = refs.map((ref) => {
      if (ref.status === 'external' || ref.resolvedId === undefined) {
        return ref.sourceId;
      }

      return ref.resolvedId;
    });

    if (_.isString(value)) {
      setValueByPath(clonedData, field, resolvedIds[0]);
    } else {
      setValueByPath(clonedData, field, resolvedIds);
    }

    resolutions.push({
      field,
      refs,
    });
  });

  return {
    data: clonedData,
    resolutions,
  };
}

/**
 * Extracts a plain-text representation of a Block for clipboard fallbacks.
 *
 * Priority:
 *  1. Tool's `referenceConfig.plainText` (field name or function)
 *  2. Tool's `conversionConfig.export`
 *  3. `data.text` when it is a string without HTML markup
 *  4. Text content of the rendered Block
 *
 * @param data - saved block data
 * @param references - normalized reference config
 * @param conversionExport - Tool conversion config export rule
 * @param renderedText - text content of the rendered Block
 */
export function extractPlainText(
  data: BlockToolData,
  references: Pick<NormalizedBlockReferenceConfig, 'plainText'>,
  conversionExport: undefined | string | ((data: BlockToolData) => string),
  renderedText: string
): string {
  if (references.plainText !== undefined) {
    if (_.isString(references.plainText)) {
      const value = getValueByPath(data, references.plainText as string);

      if (_.isString(value)) {
        return value as string;
      }
    } else if (_.isFunction(references.plainText)) {
      try {
        const value = (references.plainText as (data: BlockToolData) => string)(data);

        if (_.isString(value)) {
          return value;
        }
      } catch (e) {
        // Fall through to the next source
      }
    }
  }

  const exported = getExportString(data, conversionExport);

  if (exported !== undefined && exported.trim() !== '') {
    return exported;
  }

  return renderedText.trim();
}

/**
 * Applies a Tool's `conversionConfig.export` rule to saved data
 *
 * @param data - saved data
 * @param exportRule - string field name or function
 */
function getExportString(
  data: BlockToolData,
  exportRule: undefined | string | ((data: BlockToolData) => string)
): string | undefined {
  if (_.isFunction(exportRule)) {
    try {
      const result = (exportRule as (data: BlockToolData) => string)(data);

      return _.isString(result) ? result : undefined;
    } catch (e) {
      return undefined;
    }
  }

  if (_.isString(exportRule)) {
    const value = getValueByPath(data, exportRule as string);

    return _.isString(value) ? value as string : undefined;
  }

  return undefined;
}

/**
 * Deep-clones JSON-compatible block data
 *
 * @param data - data to clone
 */
export function cloneData<T extends object>(data: T): T {
  try {
    return JSON.parse(JSON.stringify(data)) as T;
  } catch (e) {
    return data;
  }
}

/**
 * Builds a clipboard entry for a saved Block
 *
 * @param savedData - result of Block.save()
 * @param referenceFields - reference fields declared by the Tool
 * @param plainText - plain-text representation
 */
export function composeClipboardBlock(
  savedData: Pick<SavedData, 'id' | 'tool' | 'data' | 'tunes'>,
  referenceFields: string[],
  plainText: string
): ClipboardPayloadBlock {
  const block: ClipboardPayloadBlock = {
    id: savedData.id,
    sourceId: savedData.id,
    tool: savedData.tool,
    data: savedData.data,
    plainText,
  };

  if (savedData.tunes && Object.keys(savedData.tunes).length > 0) {
    block.tunes = savedData.tunes;
  }

  if (referenceFields.length > 0) {
    block.references = {
      fields: referenceFields,
    };
  } else {
    /**
     * Declare explicitly that the Tool has no reference fields.
     * This is used on paste to detect a Tool version change.
     */
    block.references = { fields: [] };
  }

  return block;
}
