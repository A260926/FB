/**!
 * Slot mode helpers for Sortable.
 *
 * Opt-in via `Sortable.create(slot, { slotMode: true })`: the Sortable root
 * is a named <slot> inside an (open) shadow root. Its logical list is the
 * slot's directly assigned elements (`slot.assignedElements()`), which stay
 * real light-DOM children of the slot's host. The slot itself is the
 * logical container and the `from`/`to` of events; structural mutations are
 * performed on the host and each moved item's `slot` attribute is kept in
 * sync with its logical slot.
 *
 * Only direct assignment is supported. Nested slots, the default slot and
 * closed shadow roots are intentionally out of scope; ordinary containers
 * keep the upstream code path untouched.
 */

import Sortable from './Sortable.js';

import {
	expando,
	matches,
	css,
	index,
	lastChild,
	closest,
	getRect,
	getParentOrHost
} from './utils.js';

// Returns the <slot> that owns `el` as a slot-mode Sortable list, or null.
export function slotModeOf(el) {
	const slot = el && el.assignedSlot;
	const instance = slot && slot[expando];
	return slot && instance && instance.options && instance.options.slotMode ? slot : null;
}

// Logical parent of an item: its assigned <slot> in slot mode, otherwise the
// physical parent node (upstream behaviour).
export function logicalParentOf(el) {
	return slotModeOf(el) || (el && el.parentNode) || null;
}

// Index inside the logical list. Without a selector every directly assigned
// element counts (oldIndex/newIndex); with the draggable selector only
// matching assigned elements count (oldDraggableIndex/newDraggableIndex).
export function logicalIndex(el, selector) {
	const slot = slotModeOf(el);
	if (slot) {
		const items = slot.assignedElements();
		let count = 0;
		for (let i = 0; i < items.length; i++) {
			const item = items[i];
			if (item === el) {
				return count;
			}
			if (item === Sortable.clone || item.nodeName.toUpperCase() === 'TEMPLATE') {
				continue;
			}
			if (!selector || matches(item, selector)) {
				count++;
			}
		}
		return -1;
	}
	return index(el, selector);
}

// Adjacent logical item in `direction` (-1 previous / 1 next), skipping
// hidden elements and the fallback ghost, mirroring the physical sibling walk.
export function adjacentLogicalItem(el, direction, ghost) {
	const slot = slotModeOf(el);
	if (!slot) return null;
	const items = Array.prototype.slice.call(slot.assignedElements());
	let i = items.indexOf(el);
	if (i === -1) return null;
	let sibling;
	do {
		i -= direction;
		sibling = items[i];
	} while (sibling && (css(sibling, 'display') === 'none' || sibling === ghost));
	return sibling || null;
}

// Forward an outside-hit check to the sortable that owns dragEl's current
// logical list (dragEl.parentNode is the host in slot mode, which can host
// several slots and therefore has no single Sortable expando).
export function notifyOutsideCheck(dragEl, target) {
	const slot = slotModeOf(dragEl);
	if (slot) {
		slot[expando]._isOutsideThisEl(target);
	} else if (dragEl && dragEl.parentNode && dragEl.parentNode[expando]) {
		dragEl.parentNode[expando]._isOutsideThisEl(target);
	}
}

// Last logical child of a registered sortable element (the `sortables` array
// stores the raw root elements, i.e. the <slot> in slot mode).
export function lastLogicalChildOf(sortableEl) {
	const instance = sortableEl && sortableEl[expando];
	if (instance && instance.options && instance.options.slotMode) {
		const items = sortableEl.assignedElements();
		return items.length ? items[items.length - 1] : null;
	}
	return lastChild(sortableEl);
}

// Next ancestor to walk during fallback hit emulation. A light node projected
// into a slot is logically owned by that slot, which lives in the host's
// shadow tree and is not reachable through `parentNode`.
export function nextHitAncestor(node) {
	if (node && node.nodeType === 1 && node.assignedSlot) {
		return node.assignedSlot;
	}
	return getParentOrHost(node);
}

// Union rect of the draggable logical children of a sortable (slot-aware
// counterpart of getChildContainingRectFromElement).
export function draggableBounds(sortable, ghost) {
	const options = sortable.options;
	const children = options.slotMode
		? Array.prototype.slice.call(sortable.el.assignedElements())
		: Array.prototype.slice.call(sortable.el.children);
	const rect = {};
	children.forEach(child => {
		if (child.animated || child === ghost) return;
		const isDraggable = options.slotMode
			? sortable._matchesDraggable(child)
			: closest(child, options.draggable, sortable.el, false);
		if (!isDraggable) return;
		const childRect = getRect(child);
		if (!childRect) return;
		rect.left = Math.min(rect.left == null ? Infinity : rect.left, childRect.left);
		rect.top = Math.min(rect.top == null ? Infinity : rect.top, childRect.top);
		rect.right = Math.max(rect.right == null ? -Infinity : rect.right, childRect.right);
		rect.bottom = Math.max(rect.bottom == null ? -Infinity : rect.bottom, childRect.bottom);
	});
	if (rect.left == null) {
		return { left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0 };
	}
	rect.width = rect.right - rect.left;
	rect.height = rect.bottom - rect.top;
	return rect;
}
