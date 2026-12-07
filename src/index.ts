import {Leaf, RadixTrie} from './radix-trie.js'
import {fireDeterminedAction, expandHotkeyToEdges} from './utils.js'
import {SequenceTracker} from './sequence.js'
import {eventToHotkeyString} from './hotkey.js'
import {keyOwnersEqual, resolveInputContext, resolveKeyOwner} from './input-context.js'
import type {InputContext} from './input-context.js'

export {eventToHotkeyString, normalizeHotkey} from './hotkey.js'
export type {NormalizedHotkeyString} from './hotkey.js'
export {SequenceTracker, normalizeSequence} from './sequence.js'
export type {NormalizedSequenceString} from './sequence.js'
export {RadixTrie, Leaf} from './radix-trie.js'
export {resolveInputContext} from './input-context.js'
export type {InputContext, KeyOwner} from './input-context.js'

const hotkeyRadixTrie = new RadixTrie<HTMLElement>()
const elementsLeaves = new WeakMap<HTMLElement, Array<Leaf<HTMLElement>>>()
let currentTriePosition: RadixTrie<HTMLElement> | Leaf<HTMLElement> = hotkeyRadixTrie

const sequenceTracker = new SequenceTracker({
  onReset() {
    currentTriePosition = hotkeyRadixTrie
  }
})

/**
 * Picks the candidate at a terminal trie node that is allowed to act for the
 * current key position.
 *
 * Candidates are kept in registration order on the leaf; iterating backwards
 * preserves the "last registered element wins" rule for duplicate hotkeys.
 *
 * - For a key inside a real input context, only an element declaring
 *   `data-hotkey-scope` equal to that input's id may respond, and the element
 *   must live in the same physical root tree (`getRootNode()`) as the input.
 *   This keeps same-named `#editor` fields and buttons in different open shadow
 *   roots (or the Document) isolated. Light-DOM inputs projected into a slot
 *   still report the Document as their root, so Document-level scoped buttons
 *   match them.
 * - For a non-input key, only unscoped (`data-hotkey-scope` absent) global
 *   actions are eligible; scoped buttons never fire outside their input.
 */
function findMatchingElement(leaf: Leaf<HTMLElement>, context: InputContext | null): HTMLElement | undefined {
  for (let i = leaf.children.length - 1; i >= 0; i -= 1) {
    const elementToFire = leaf.children[i]
    const scope = elementToFire.getAttribute('data-hotkey-scope')
    if (context) {
      if (scope !== null && scope === context.scopeId && elementToFire.getRootNode() === context.root) {
        return elementToFire
      }
    } else if (scope === null) {
      return elementToFire
    }
  }
  return undefined
}

function keyDownHandler(event: KeyboardEvent) {
  if (event.defaultPrevented) return
  if (event.target == null) return

  const keyString = eventToHotkeyString(event)
  const owner = resolveKeyOwner(event)

  // A multi-key sequence belongs to the real input node and root tree that
  // started its prefix. If the next key lands in the non-input area, another
  // input node, or the same input after it moved to a different root, discard
  // the old prefix first and match the new key from the trie root.
  if (sequenceTracker.owner !== null && !keyOwnersEqual(sequenceTracker.owner, owner)) {
    sequenceTracker.reset()
  }

  // If the user presses a hotkey that doesn't exist in the Trie,
  // they've pressed a wrong key-combo and we should reset the flow
  const newTriePosition = (currentTriePosition as RadixTrie<HTMLElement>).get(keyString)
  if (!newTriePosition) {
    sequenceTracker.reset()
    return
  }
  sequenceTracker.registerKeypress(event)

  currentTriePosition = newTriePosition
  if (newTriePosition instanceof Leaf) {
    const context = resolveInputContext(event)
    const elementToFire = findMatchingElement(newTriePosition, context)

    if (elementToFire) {
      fireDeterminedAction(elementToFire, sequenceTracker.path)
      event.preventDefault()
    }

    sequenceTracker.reset()
  }
}

export function install(element: HTMLElement, hotkey?: string): void {
  // Install the keydown handler if this is the first install
  if (Object.keys(hotkeyRadixTrie.children).length === 0) {
    document.addEventListener('keydown', keyDownHandler)
  }

  const hotkeys = expandHotkeyToEdges(hotkey || element.getAttribute('data-hotkey') || '')
  const leaves = hotkeys.map(h => (hotkeyRadixTrie.insert(h) as Leaf<HTMLElement>).add(element))
  elementsLeaves.set(element, leaves)
}

export function uninstall(element: HTMLElement): void {
  const leaves = elementsLeaves.get(element)
  if (leaves && leaves.length) {
    for (const leaf of leaves) {
      leaf && leaf.delete(element)
    }
  }
  elementsLeaves.delete(element)

  if (Object.keys(hotkeyRadixTrie.children).length === 0) {
    document.removeEventListener('keydown', keyDownHandler)
  }
}
