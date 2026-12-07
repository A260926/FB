import {NormalizedHotkeyString, eventToHotkeyString, normalizeHotkey} from './hotkey.js'
import {keyOwnersEqual, resolveKeyOwner} from './input-context.js'
import type {KeyOwner} from './input-context.js'

interface SequenceTrackerOptions {
  onReset?: () => void
}

export const SEQUENCE_DELIMITER = ' '

const sequenceBrand = Symbol('sequence')

/**
 * Sequence of hotkeys, separated by spaces. For example, `Mod+m g`. Obtain one through the `SequenceTracker` class or
 * by normalizing a string with `normalizeSequence`.
 */
export type NormalizedSequenceString = string & {[sequenceBrand]: true}

export class SequenceTracker {
  static readonly CHORD_TIMEOUT = 1500

  private _path: readonly NormalizedHotkeyString[] = []
  private _owner: KeyOwner | null = null
  private timer: number | null = null
  private onReset

  constructor({onReset}: SequenceTrackerOptions = {}) {
    this.onReset = onReset
  }

  get path(): readonly NormalizedHotkeyString[] {
    return this._path
  }

  get sequence(): NormalizedSequenceString {
    return this._path.join(SEQUENCE_DELIMITER) as NormalizedSequenceString
  }

  /**
   * Attribution owner of the prefix currently accumulated. `null` after a reset
   * or timeout. A prefix is owned by the real input node and root tree of its
   * first key; non-input keys share the global owner.
   */
  get owner(): KeyOwner | null {
    return this._owner
  }

  registerKeypress(event: KeyboardEvent): void {
    const owner = resolveKeyOwner(event)
    if (this._owner !== null && !keyOwnersEqual(this._owner, owner)) {
      // The next key belongs to another real input/root or to the non-input
      // area: discard the previous prefix so this key starts a fresh sequence on
      // its own attribution. Callers do not need to pass context or reset.
      this.killTimer()
      this._path = []
    }
    this._owner = owner
    this._path = [...this._path, eventToHotkeyString(event)]
    this.startTimer()
  }

  reset(): void {
    this.killTimer()
    this._path = []
    this._owner = null
    this.onReset?.()
  }

  private killTimer(): void {
    if (this.timer != null) {
      window.clearTimeout(this.timer)
    }
    this.timer = null
  }

  private startTimer(): void {
    this.killTimer()
    this.timer = window.setTimeout(() => this.reset(), SequenceTracker.CHORD_TIMEOUT)
  }
}

export function normalizeSequence(sequence: string): NormalizedSequenceString {
  return sequence
    .split(SEQUENCE_DELIMITER)
    .map(h => normalizeHotkey(h))
    .join(SEQUENCE_DELIMITER) as NormalizedSequenceString
}
