import { DIRECTION, type Selection } from '../../core/utils';
import IMask from '../../core/holder';
import createMask from '../factory';
import type Masked from '../base';
import type MaskedPattern from '../pattern';
import PatternFixedDefinition from './fixed-definition';
import PatternInputDefinition from './input-definition';
import type PatternBlock from './block';


/** Value migrated for a single named top-level block */
export
type ReconfigureBlockPayload =
  | { mode: 'empty' }
  | { mode: 'typed'; value: unknown }
  | { mode: 'raw'; value: string };

/** Endpoint anchored to a unique top-level block and the number of its
 *  unmasked/input characters preceding the endpoint (fixed prefixes and
 *  thousands separators are not counted) */
export
type ReconfigureBlockAnchor = {
  name: string,
  offset: number,
};

export
type ReconfigureAnchoredSelection = {
  start: ReconfigureBlockAnchor,
  end: ReconfigureBlockAnchor,
};

/** Self-contained snapshot of one named-block layout side of a switch */
export
type ReconfigureBlockLayoutSnapshot = {
  options: Record<string, any>,
  blocks: Record<string, ReconfigureBlockPayload>,
  /** Selection in display coordinates of this layout */
  selection: Selection,
  /** Selection anchors resolved in this layout */
  anchors: ReconfigureAnchoredSelection,
};

export
type ReconfigureBlocksSuccess = {
  ok: true,
  /** Newly built pattern with migrated block values */
  masked: MaskedPattern<any>,
  /** Migrated selection in the new layout display coordinates */
  selection: Selection,
  before: ReconfigureBlockLayoutSnapshot,
  after: ReconfigureBlockLayoutSnapshot,
};

export
type ReconfigureBlocksFailure = {
  ok: false,
  reason: string,
};

export
type ReconfigureBlocksResult = ReconfigureBlocksSuccess | ReconfigureBlocksFailure;


const CUSTOM_HOOK_KEYS = ['prepare', 'prepareChar', 'validate', 'commit'] as const;


function isPlainConfig (value: unknown): value is Record<string, any> {
  return Boolean(value) && typeof value === 'object' && !Array.isArray(value) &&
    (value as object).constructor?.name === 'Object';
}

function hasCustomHooks (obj: unknown): boolean {
  if (!obj || typeof obj !== 'object') return false;
  return CUSTOM_HOOK_KEYS.some(key => typeof (obj as Record<string, unknown>)[key] === 'function');
}

/** Captures the serializable (for history) configuration of a live pattern */
export function snapshotPatternOptions (pattern: MaskedPattern<any>): Record<string, any> {
  return {
    mask: pattern.mask,
    blocks: pattern.blocks ? { ...pattern.blocks } : pattern.blocks,
    definitions: pattern.definitions ? { ...pattern.definitions } : pattern.definitions,
    placeholderChar: pattern.placeholderChar,
    displayChar: pattern.displayChar,
    lazy: pattern.lazy,
    eager: pattern.eager,
    overwrite: pattern.overwrite,
    skipInvalid: pattern.skipInvalid,
    autofix: pattern.autofix,
    prepare: pattern.prepare,
    prepareChar: pattern.prepareChar,
    validate: pattern.validate,
    commit: pattern.commit,
  };
}

/** Merges the explicit switch options over the current pattern configuration */
function resolveEffectiveOptions (pattern: MaskedPattern<any>, options: Record<string, any>): Record<string, any> {
  const base = snapshotPatternOptions(pattern);
  const merged: Record<string, any> = { ...base, ...options };

  if (base.blocks || options.blocks) {
    merged.blocks = { ...(base.blocks || {}), ...(options.blocks || {}) };
  }
  if (base.definitions || options.definitions) {
    merged.definitions = { ...(base.definitions || {}), ...(options.definitions || {}) };
  }

  // top-level model is never nested in another mask for InputMask
  delete merged.parent;
  return merged;
}

/** Only upstream built-in masks and plain configs are supported */
function isSupportedConfig (options: Record<string, any>): boolean {
  if (hasCustomHooks(options)) return false;

  const blocks = options.blocks;
  if (blocks != null) {
    if (!isPlainConfig(blocks)) return false;
    for (const name of Object.keys(blocks)) {
      const blockOpts = blocks[name];
      if (isPlainConfig(blockOpts) && hasCustomHooks(blockOpts)) return false;
    }
  }

  return true;
}

type NamedBlockEntry = {
  name: string,
  index: number,
  block: Masked,
};

/** A reconfigurable layout must consist of unique named top-level blocks and
 *  fixed separators only: no bare editable definition slots and no name
 *  referenced by multiple top-level positions */
function isSupportedNamedPattern (pattern: MaskedPattern<any>): boolean {
  if (!pattern || !(pattern instanceof IMask.MaskedPattern)) return false;

  for (const block of pattern._blocks) {
    if (block instanceof PatternInputDefinition) return false;
  }

  for (const indices of Object.values(pattern._maskedBlocks)) {
    if (indices.length !== 1) return false;
  }

  return true;
}

/** Named top-level blocks ordered by their position in the pattern */
function getNamedBlockEntries (pattern: MaskedPattern<any>): Array<NamedBlockEntry> {
  const entries: Array<NamedBlockEntry> = [];
  for (const [name, indices] of Object.entries(pattern._maskedBlocks)) {
    for (const index of indices) {
      entries.push({ name, index, block: pattern._blocks[index] as unknown as Masked });
    }
  }
  return entries.sort((a, b) => a.index - b.index);
}

function getNamedBlockMap (pattern: MaskedPattern<any>): Map<string, NamedBlockEntry> {
  return new Map(getNamedBlockEntries(pattern).map(entry => [entry.name, entry]));
}

function blockNameAt (pattern: MaskedPattern<any>, blockIndex: number): string | undefined {
  for (const [name, indices] of Object.entries(pattern._maskedBlocks)) {
    if (indices.includes(blockIndex)) return name;
  }
  return undefined;
}

/** Number of input/unmasked characters inside a block display prefix */
function inputPrefixCount (block: PatternBlock, displayOffset: number): number {
  const length = block.displayValue.length;
  const offset = Math.max(0, Math.min(displayOffset, length));
  try {
    return block.extractInput(0, offset).length;
  } catch {
    return offset;
  }
}

/** Resolves a display coordinate to a named-block anchor */
function resolveEndpoint (pattern: MaskedPattern<any>, pos: number): ReconfigureBlockAnchor {
  const totalLength = pattern.displayValue.length;
  const clampedPos = Math.max(0, Math.min(pos, totalLength));

  let accLength = 0;
  for (let bi = 0; bi < pattern._blocks.length; ++bi) {
    const block = pattern._blocks[bi];
    const blockStart = accLength;
    const blockLength = block.displayValue.length;
    accLength += blockLength;

    if (clampedPos <= accLength) {
      const offsetInBlock = Math.max(0, Math.min(clampedPos - blockStart, blockLength));
      const name = blockNameAt(pattern, bi);

      if (name) {
        return { name, offset: inputPrefixCount(block, offsetInBlock) };
      }

      // Endpoint sits on/at a fixed separator boundary: prefer the nearest
      // named block on the left, anchored at its tail.
      for (let left = bi - 1; left >= 0; --left) {
        const leftName = blockNameAt(pattern, left);
        if (leftName) {
          const leftBlock = pattern._blocks[left];
          return { name: leftName, offset: inputPrefixCount(leftBlock, leftBlock.displayValue.length) };
        }
      }

      // Leading fixed chars before the first named block: anchor at its start.
      for (let right = bi + 1; right < pattern._blocks.length; ++right) {
        const rightName = blockNameAt(pattern, right);
        if (rightName) return { name: rightName, offset: 0 };
      }

      return { name: '', offset: 0 };
    }
  }

  // Position at/after the end: fall back to the last named block tail.
  const entries = getNamedBlockEntries(pattern);
  const last = entries[entries.length - 1];
  if (last) return { name: last.name, offset: inputPrefixCount(last.block, last.block.displayValue.length) };
  return { name: '', offset: 0 };
}

function anchorSelection (pattern: MaskedPattern<any>, selection: Selection): ReconfigureAnchoredSelection {
  return {
    start: resolveEndpoint(pattern, selection.start),
    end: resolveEndpoint(pattern, selection.end),
  };
}

/** Display offset inside a block for the given number of preceding input chars */
function anchorOffsetToDisplay (entry: NamedBlockEntry, inputOffset: number): number {
  const block = entry.block as unknown as PatternBlock;
  const length = block.displayValue.length;
  const totalInput = inputPrefixCount(block, length);
  const clamped = Math.max(0, Math.min(inputOffset, totalInput));

  if (clamped <= 0) {
    // Before the first input char: skip fixed prefixes inside the block.
    const inputStart = block.nearestInputPos(0, DIRECTION.NONE);
    return Math.max(0, Math.min(inputStart, length));
  }

  if (clamped >= totalInput) return length; // beyond block input length -> block tail

  for (let offset = 0; offset <= length; ++offset) {
    if (inputPrefixCount(block, offset) >= clamped) return offset;
  }
  return length;
}

/** Maps an anchored endpoint into the new layout display coordinates */
function mapAnchor (
  oldPattern: MaskedPattern<any>,
  newPattern: MaskedPattern<any>,
  anchor: ReconfigureBlockAnchor,
  oldEntries: Array<NamedBlockEntry>,
  newMap: Map<string, NamedBlockEntry>,
): number {
  const newEntry = newMap.get(anchor.name);
  if (newEntry) {
    return newPattern._blockStartPos(newEntry.index) + anchorOffsetToDisplay(newEntry, anchor.offset);
  }

  // Owner block disappeared: land at the start of the first still existing
  // named block to its right in the old layout.
  const oldEntry = oldEntries.find(entry => entry.name === anchor.name);
  if (oldEntry) {
    for (const candidate of oldEntries) {
      if (candidate.index > oldEntry.index && newMap.has(candidate.name)) {
        const retained = newMap.get(candidate.name)!;
        return newPattern._blockStartPos(retained.index);
      }
    }
  }

  // Nothing to the right: end of the new text.
  return newPattern.displayValue.length;
}

function mapSelection (
  oldPattern: MaskedPattern<any>,
  newPattern: MaskedPattern<any>,
  anchors: ReconfigureAnchoredSelection,
): Selection {
  const oldEntries = getNamedBlockEntries(oldPattern);
  const newMap = getNamedBlockMap(newPattern);
  const maxPos = newPattern.displayValue.length;

  const start = Math.max(0, Math.min(mapAnchor(oldPattern, newPattern, anchors.start, oldEntries, newMap), maxPos));
  const end = Math.max(0, Math.min(mapAnchor(oldPattern, newPattern, anchors.end, oldEntries, newMap), maxPos));

  // Independent endpoint mapping may reverse the order; smaller one is start.
  return { start: Math.min(start, end), end: Math.max(start, end) };
}

/** Captures the lossless migration payload of a live block */
function captureBlockPayload (block: Masked): ReconfigureBlockPayload {
  const unmasked = String(block.unmaskedValue ?? '');
  const rawInput = String(block.rawInputValue ?? '');

  if (unmasked === '' && rawInput === '') return { mode: 'empty' };

  // Complete blocks migrate by typedValue equality; incomplete ones keep the
  // verbatim raw user input of the block.
  if (block.isComplete) return { mode: 'typed', value: block.typedValue };
  return { mode: 'raw', value: rawInput };
}

/** Replays a captured payload into a freshly built block; reports losslessness */
function applyBlockPayload (block: Masked, payload: ReconfigureBlockPayload): boolean {
  if (payload.mode === 'empty') {
    block.reset();
    return true;
  }

  if (payload.mode === 'typed') {
    block.typedValue = payload.value;
    return block.typedValueEquals(payload.value);
  }

  block.rawInputValue = payload.value;
  return block.rawInputValue === payload.value;
}

/** Builds a pattern model from plain options; null when it cannot be a pattern */
function createReconfigurePattern (options: Record<string, any>): MaskedPattern<any> | null {
  try {
    const pattern = createMask(options as any) as MaskedPattern<any>;
    return pattern instanceof IMask.MaskedPattern ? pattern : null;
  } catch {
    return null;
  }
}

/** Renders static separators and (for non-lazy layouts) required placeholders */
function materializeLayout (pattern: MaskedPattern<any>): void {
  for (const block of pattern._blocks) {
    if (block instanceof PatternFixedDefinition) {
      block._appendPlaceholder();
    } else if (!pattern.lazy) {
      block._appendPlaceholder((block as unknown as MaskedPattern)._blocks?.length);
    }
  }
}

/** Builds a reconfigured pattern from a history snapshot and replays values */
export function buildBlockLayoutSnapshot (
  snapshot: ReconfigureBlockLayoutSnapshot,
): MaskedPattern<any> | null {
  const pattern = createReconfigurePattern(snapshot.options);
  if (!pattern) return null;
  if (!isSupportedNamedPattern(pattern)) return null;

  const map = getNamedBlockMap(pattern);
  for (const [name, payload] of Object.entries(snapshot.blocks)) {
    const entry = map.get(name);
    if (!entry || !applyBlockPayload(entry.block, payload)) return null;
  }

  materializeLayout(pattern);
  return pattern;
}

/**
 * Validates and performs a named-block layout reconfiguration.
 * Builds the new model aside and only reads the current one, so any failure
 * leaves the old options, model, text, selection and history untouched.
 */
export function reconfigurePatternBlocks (
  currentPattern: MaskedPattern<any>,
  options: unknown,
  selection: Selection = { start: 0, end: 0 },
): ReconfigureBlocksResult {
  if (!isPlainConfig(options)) return { ok: false, reason: 'invalid-options' };
  if (!isSupportedConfig(options)) return { ok: false, reason: 'unsupported-config' };
  if (!isSupportedNamedPattern(currentPattern)) return { ok: false, reason: 'current-layout-unsupported' };

  const effectiveOptions = resolveEffectiveOptions(currentPattern, options);
  if (!isSupportedConfig(effectiveOptions)) return { ok: false, reason: 'unsupported-config' };

  const nextPattern = createReconfigurePattern(effectiveOptions);
  if (!nextPattern) return { ok: false, reason: 'not-pattern-model' };
  if (!isSupportedNamedPattern(nextPattern)) {
    return { ok: false, reason: 'invalid-pattern-layout' };
  }

  const oldMap = getNamedBlockMap(currentPattern);
  const newMap = getNamedBlockMap(nextPattern);
  const oldAnchors = anchorSelection(currentPattern, selection);

  // Snapshot every old block value first (including blocks that disappear).
  const beforeBlocks: Record<string, ReconfigureBlockPayload> = {};
  for (const [name, entry] of oldMap) {
    beforeBlocks[name] = captureBlockPayload(entry.block);
  }

  // Migrate retained blocks by name; new blocks stay empty.
  const afterBlocks: Record<string, ReconfigureBlockPayload> = {};
  for (const [name, entry] of newMap) {
    const oldPayload = beforeBlocks[name];
    if (!oldPayload) {
      entry.block.reset();
      afterBlocks[name] = { mode: 'empty' };
      continue;
    }

    if (!applyBlockPayload(entry.block, oldPayload)) {
      return { ok: false, reason: `incompatible-block:${name}` };
    }
    afterBlocks[name] = captureBlockPayload(entry.block);
  }

  // Render static separators and placeholders before mapping display coordinates.
  materializeLayout(nextPattern);

  const nextSelection = mapSelection(currentPattern, nextPattern, oldAnchors);
  const nextAnchors = anchorSelection(nextPattern, nextSelection);

  const before: ReconfigureBlockLayoutSnapshot = {
    options: snapshotPatternOptions(currentPattern),
    blocks: beforeBlocks,
    selection: { start: selection.start, end: selection.end },
    anchors: oldAnchors,
  };

  const after: ReconfigureBlockLayoutSnapshot = {
    options: effectiveOptions,
    blocks: afterBlocks,
    selection: { start: nextSelection.start, end: nextSelection.end },
    anchors: nextAnchors,
  };

  return { ok: true, masked: nextPattern, selection: nextSelection, before, after };
}
