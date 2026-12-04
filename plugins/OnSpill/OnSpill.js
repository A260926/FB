import { getChild } from '../../src/utils.js';


const drop = function({
	originalEvent,
	putSortable,
	dragEl,
	activeSortable,
	dispatchSortableEvent,
	hideGhostForTarget,
	unhideGhostForTarget
}) {
	if (!originalEvent) return;
	let toSortable = putSortable || activeSortable;
	hideGhostForTarget();
	let touch = originalEvent.changedTouches && originalEvent.changedTouches.length ? originalEvent.changedTouches[0] : originalEvent;
	let target = document.elementFromPoint(touch.clientX, touch.clientY);

	// Pierce an open shadow root (slot mode) the same way the fallback drag
	// emulation does, so a release over slotted content resolves to the real
	// panel instead of the host/slot boundary.
	let deepTarget = target;
	while (deepTarget && deepTarget.shadowRoot) {
		deepTarget = deepTarget.shadowRoot.elementFromPoint(touch.clientX, touch.clientY);
		if (!deepTarget) break;
	}
	if (deepTarget) {
		target = deepTarget;
	}

	unhideGhostForTarget();
	// Slot mode compares against the logical slot's assigned elements rather
	// than `slot.contains(...)` (assigned light nodes are not DOM descendants
	// of the slot). This prevents a legally received panel from being judged
	// as a spill.
	if (toSortable && !toSortable._containsLogicalTarget(target)) {
		dispatchSortableEvent('spill');
		this.onSpill({ dragEl, putSortable });
	}
};

function Revert() {}

Revert.prototype = {
	startIndex: null,
	dragStart({ oldDraggableIndex }) {
		this.startIndex = oldDraggableIndex;
	},
	onSpill({ dragEl, putSortable }) {
		this.sortable.captureAnimationState();
		if (putSortable) {
			putSortable.captureAnimationState();
		}

		const sortable = this.sortable;

		if (sortable.options.slotMode) {
			// Cancel the spill and restore source attribution plus the
			// original logical position among the draggable items.
			if (sortable.el.name) {
				dragEl.setAttribute('slot', sortable.el.name);
			}
			let nextSibling = sortable._getNthDraggable(this.startIndex);

			if (nextSibling) {
				sortable._getHost().insertBefore(dragEl, nextSibling);
			} else {
				sortable._insertLogical(dragEl, 'end');
			}
		} else {
			let nextSibling = getChild(sortable.el, this.startIndex, this.options);

			if (nextSibling) {
				sortable.el.insertBefore(dragEl, nextSibling);
			} else {
				sortable.el.appendChild(dragEl);
			}
		}

		sortable.animateAll();
		if (putSortable) {
			putSortable.animateAll();
		}
	},
	drop
};

Object.assign(Revert, {
	pluginName: 'revertOnSpill'
});


function Remove() {}

Remove.prototype = {
	onSpill({ dragEl, putSortable }) {
		const parentSortable = putSortable || this.sortable;
		parentSortable.captureAnimationState();
		// In slot mode dragEl.parentNode is the target/source host, which is
		// exactly where the node lives; removing it detaches the panel.
		dragEl.parentNode && dragEl.parentNode.removeChild(dragEl);
		parentSortable.animateAll();
	},
	drop
};

Object.assign(Remove, {
	pluginName: 'removeOnSpill'
});


export default [Remove, Revert];

export {
	Remove as RemoveOnSpill,
	Revert as RevertOnSpill
};
