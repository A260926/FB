import { Fragment } from './create-element';
import { NULL } from './constants';
import options from './options';

/**
 * @typedef {import('./internal').VNode} VNode
 * @typedef {import('./internal').PreactElement} PreactElement
 * @typedef {import('./internal').Ref<any>} Ref
 */

/**
 * Handles belonging to currently mounted ref Fragments. A commit refreshes
 * every live handle, so a descendant that updates its own output keeps its
 * ancestor Fragment groups current without the ancestors re-rendering.
 * @type {Set<FragmentHandle>}
 */
const activeHandles = new Set();

/**
 * Handle exposed through the `ref` of an explicit `<Fragment ref={...}>`.
 * It tracks the group's current top-level DOM nodes without inserting any
 * wrapper element, and relays native bubbling events from those nodes.
 */
export class FragmentHandle {
	constructor() {
		/** @type {PreactElement[]} Current member nodes, in render order. */
		this._nodes = [];
		/**
		 * Registered listeners. Every entry owns a unique `wrapper`, even when
		 * two handles (or two registrations elsewhere) wrap the same listener
		 * function, so native de-duplication cannot couple the groups.
		 * @type {Array<{type: string, listener: Function, wrapper: Function}>}
		 */
		this._listeners = [];
		/** The vnode whose subtree this handle collects from. */
		this._vnode = NULL;
		/** Set once the owning Fragment has been unmounted. */
		this._disposed = false;
		/** Cleanup returned by a callback ref, mirroring `applyRef`. */
		this._refCleanup = NULL;
	}

	/**
	 * Snapshot of the group's current top-level Element and Text nodes,
	 * in render order. A fresh array is returned on every call; holding onto
	 * a previous result keeps that snapshot even after the group changes.
	 * @returns {PreactElement[]}
	 */
	getDOMNodes() {
		return this._disposed ? [] : this._nodes.slice();
	}

	/**
	 * Listen for a native bubbling event dispatched from any current member
	 * of the group. The same `type`/`listener` pair is only bound once.
	 * @param {string} type
	 * @param {(event: Event) => void} listener
	 */
	addEventListener(type, listener) {
		if (this._disposed || typeof listener != 'function') return;
		for (let i = 0; i < this._listeners.length; i++) {
			if (
				this._listeners[i].type === type &&
				this._listeners[i].listener === listener
			) {
				return;
			}
		}
		const entry = {
			type,
			listener,
			wrapper: event => listener(event)
		};
		this._listeners.push(entry);
		for (let i = 0; i < this._nodes.length; i++) {
			this._nodes[i].addEventListener(type, entry.wrapper);
		}
	}

	/**
	 * Remove a listener previously added through this handle. Removing a
	 * listener that was never registered is a no-op.
	 * @param {string} type
	 * @param {(event: Event) => void} listener
	 */
	removeEventListener(type, listener) {
		for (let i = 0; i < this._listeners.length; i++) {
			const entry = this._listeners[i];
			if (entry.type === type && entry.listener === listener) {
				this._listeners.splice(i, 1);
				for (let j = 0; j < this._nodes.length; j++) {
					this._nodes[j].removeEventListener(type, entry.wrapper);
				}
				return;
			}
		}
	}

	/**
	 * Replace the member set after a commit. Listeners follow the members:
	 * they detach from removed roots and attach to added roots, while roots
	 * that survive keep their existing bindings exactly once.
	 * @param {PreactElement[]} nodes
	 */
	_setNodes(nodes) {
		if (this._disposed) return;
		const prev = this._nodes;
		this._nodes = nodes;
		for (let l = 0; l < this._listeners.length; l++) {
			const entry = this._listeners[l];
			for (let i = 0; i < prev.length; i++) {
				if (nodes.indexOf(prev[i]) === -1) {
					prev[i].removeEventListener(entry.type, entry.wrapper);
				}
			}
			for (let i = 0; i < nodes.length; i++) {
				if (prev.indexOf(nodes[i]) === -1) {
					nodes[i].addEventListener(entry.type, entry.wrapper);
				}
			}
		}
	}

	/** Detach every native binding when the owning Fragment unmounts. */
	_dispose() {
		for (let l = 0; l < this._listeners.length; l++) {
			const entry = this._listeners[l];
			for (let i = 0; i < this._nodes.length; i++) {
				this._nodes[i].removeEventListener(entry.type, entry.wrapper);
			}
		}
		this._nodes = [];
		this._listeners = [];
		this._vnode = NULL;
		this._disposed = true;
		activeHandles.delete(this);
	}
}

/**
 * Whether `vnode` is an explicit Fragment that carries a `ref`.
 * @param {VNode} vnode
 * @returns {boolean}
 */
export function isRefFragment(vnode) {
	return !!vnode && vnode.type === Fragment && !!vnode.ref;
}

/**
 * Reuse the handle previously attached to a matched vnode, or create one.
 * Matched vnodes keep the same handle across re-renders and keyed reorders.
 * @param {VNode} newVNode
 * @param {VNode} oldVNode
 * @returns {FragmentHandle}
 */
export function ensureFragmentHandle(newVNode, oldVNode) {
	let handle = oldVNode && oldVNode._fragmentHandle;
	if (!handle || handle._disposed) {
		handle = new FragmentHandle();
		activeHandles.add(handle);
	}
	handle._vnode = newVNode;
	newVNode._fragmentHandle = handle;
	return handle;
}

/**
 * Re-collect every live handle's members. Runs at the start of each commit,
 * so handles whose subtree changed through a descendant-only setState still
 * report the committed set when refs and layout effects observe them.
 */
export function refreshFragmentHandles() {
	activeHandles.forEach(handle => {
		if (!handle._disposed && handle._vnode) {
			handle._setNodes(collectFragmentDOM(handle._vnode));
		}
	});
}

/**
 * Attach a Fragment ref to its handle, following the same rules as
 * `applyRef`: callback refs may return a cleanup stored on the handle,
 * object refs receive the handle directly. An object ref already pointing at
 * another live handle (e.g. one ref object passed to several Fragments)
 * keeps its existing value rather than being overwritten mid-tree.
 * @param {Ref} ref
 * @param {FragmentHandle} handle
 * @param {VNode} vnode
 */
export function attachFragmentRef(ref, handle, vnode) {
	try {
		if (typeof ref == 'function') {
			handle._refCleanup = ref(handle) || 1;
		} else if (ref && (ref.current == NULL || ref.current === handle)) {
			ref.current = handle;
		}
	} catch (e) {
		options._catchError(e, vnode);
	}
}

/**
 * Detach a Fragment ref using the existing cleanup rules: a returned cleanup
 * runs, otherwise the callback receives `null`; object refs are cleared only
 * while they still point at this handle.
 * @param {Ref} ref
 * @param {FragmentHandle} handle
 * @param {VNode} vnode
 */
export function detachFragmentRef(ref, handle, vnode) {
	if (!ref || !handle) return;
	try {
		if (typeof ref == 'function') {
			const cleanup = handle._refCleanup;
			handle._refCleanup = NULL;
			if (typeof cleanup == 'function') cleanup();
			else ref(NULL);
		} else if (ref.current === handle) {
			ref.current = NULL;
		}
	} catch (e) {
		options._catchError(e, vnode);
	}
}

/**
 * Tear down the ref state owned by an unmounting Fragment vnode.
 * @param {VNode} vnode
 */
export function unmountFragmentRefs(vnode) {
	const handle = vnode._fragmentHandle;
	if (handle) {
		if (vnode.type === Fragment && vnode.ref) {
			detachFragmentRef(vnode.ref, handle, vnode);
		}
		handle._dispose();
	}
	vnode._fragmentHandle = NULL;
}

/**
 * Collect the live top-level DOM nodes owned by a Fragment vnode. Function
 * components and nested Fragments are flattened, real DOM nodes stop the
 * descent, empty output contributes nothing, and portal children rendered in
 * a remote container are never part of the group. Neighboring nodes inserted
 * manually or owned by sibling components are not visited.
 * @param {VNode} vnode
 * @returns {PreactElement[]}
 */
export function collectFragmentDOM(vnode) {
	/** @type {PreactElement[]} */
	const out = [];
	walk(vnode, out);
	return out;
}

/**
 * @param {VNode} vnode
 * @param {PreactElement[]} out
 */
function walk(vnode, out) {
	const children = vnode && vnode._children;
	if (!children) return;
	for (let i = 0; i < children.length; i++) {
		const child = children[i];
		if (!child) continue;

		// A portal renders into another container: its nodes don't belong to
		// this group even though they hang off the same vnode tree.
		if (child.props && child.props._parentDom) continue;

		if (typeof child.type == 'function') {
			walk(child, out);
		} else if (child._dom) {
			out.push(child._dom);
		}
	}
}
