/**
 * @internal
 *
 * Registry that coordinates `sync-group` carousels sharing the same content key within the same
 * owner document. Groups are keyed by the document they live in so carousels inside different
 * documents (including shadow roots) never interact with each other.
 *
 * A group holds a single "current content key". The first carousel to join establishes the key
 * from its current original slide; later members follow the existing key. Navigation intents
 * (navigation buttons, keyboard, dragging or `goToSlide`) propose new keys, while scroll events,
 * intersection observers and the internal jumps performed by `loop` never do.
 */

import type SlCarousel from './carousel.component.js';

interface SyncGroup {
  /** The content key the whole group is currently pointing at, or `null` until established. */
  key: string | null;
  /** All connected carousels currently participating in the group. */
  members: Set<SlCarousel>;
}

// One registry per owner document. Shadow roots are not documents, so a member living inside a
// ShadowRoot is coordinated with the members of the surrounding document, which matches the
// "same ownerDocument" requirement.
const registries = new WeakMap<Document, Map<string, SyncGroup>>();

function getRegistry(ownerDocument: Document): Map<string, SyncGroup> {
  let registry = registries.get(ownerDocument);

  if (!registry) {
    registry = new Map();
    registries.set(ownerDocument, registry);
  }

  return registry;
}

function getGroup(ownerDocument: Document, name: string): SyncGroup | undefined {
  return getRegistry(ownerDocument).get(name);
}

/** Joins a carousel to the named sync group, creating it when this is the first member. */
export function joinSyncGroup(carousel: SlCarousel, name: string): SyncGroup {
  const registry = getRegistry(carousel.ownerDocument);
  let group = registry.get(name);

  if (!group) {
    group = { key: null, members: new Set<SlCarousel>() };
    registry.set(name, group);
  }

  group.members.add(carousel);

  return group;
}

/** Removes a carousel from the named sync group and destroys empty groups. */
export function leaveSyncGroup(carousel: SlCarousel, name: string): void {
  const registry = registries.get(carousel.ownerDocument);

  if (!registry) {
    return;
  }

  const group = registry.get(name);

  if (!group) {
    return;
  }

  group.members.delete(carousel);

  // An empty group is destroyed so that a group created later with the same name starts fresh,
  // with its first member re-establishing the current content key.
  if (group.members.size === 0) {
    registry.delete(name);
  }
}

/**
 * Proposes a new content key on behalf of a carousel. This is the *only* way the group key
 * changes: it is called when a navigation intent has been determined, never from scroll or
 * IntersectionObserver callbacks (including the instant repositioning done by `loop`).
 *
 * Returns `true` when the proposal actually changed the group key, so the caller knows whether
 * it should emit `sl-sync-change`.
 */
export function proposeSyncKey(carousel: SlCarousel, name: string, key: string): boolean {
  const group = getGroup(carousel.ownerDocument, name);

  if (!group || !group.members.has(carousel)) {
    return false;
  }

  // Repeated navigation to the same key must not emit another group event or re-trigger follows.
  if (group.key === key) {
    return false;
  }

  group.key = key;

  for (const member of group.members) {
    if (member !== carousel) {
      member.followSyncKey(key);
    }
  }

  return true;
}

/** Returns the current key of the named group, or `null` when the group does not exist yet. */
export function getSyncKey(carousel: SlCarousel, name: string): string | null {
  return getGroup(carousel.ownerDocument, name)?.key ?? null;
}

/**
 * Adopts a key for a newly created group whose first member joined before its slides were ready.
 * Unlike `proposeSyncKey` this emits nothing and triggers no follows: it only records the key the
 * first member is already sitting on.
 */
export function establishSyncKey(carousel: SlCarousel, name: string, key: string): void {
  const group = getGroup(carousel.ownerDocument, name);

  if (group && group.members.has(carousel) && group.key === null) {
    group.key = key;
  }
}
