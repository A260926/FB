"use strict"

var Vnode = require("./vnode")
var hyperscriptVnode = require("./hyperscriptVnode")
var domFor = require("./domFor")
var delayedRemoval = require("./delayedRemoval")

var PORTAL_TAG = ">"

// Symbol used to tag every DOM node a portal creates, pointing at its owning
// entry. Ownership is therefore independent of DOM geometry: a portal range
// can be zero, one or many nodes long, can move between targets and can sit
// next to foreign nodes without any of them ever being mistaken for portal
// content.
var OWN_KEY = Symbol.for("mithril.portal.owner")

// WeakMap<target element, Map<app root, Registry>>
//
// Every application root gets its own registry per target. Portals of
// different roots never interact, so equal keys in different roots can never
// be merged and no ordering is imposed across roots.
var registries = new WeakMap()

// Direct vnode -> entry lookup, so an exiting vnode retained by a delayed
// removal can still find its entry outside of a render pass.
var entryOf = new WeakMap()

// Render-pass state, driven by render.js via beginRender/endRender.
var currentRoot = null
var touched = null
var groupStack = null
// Persistent map: sibling-list array -> stable group token. It outlives a
// render pass because the previous arrays stay reachable through dom.vnodes;
// an updated list inherits its token from the old array, so a logical parent
// keeps its identity even though normalized arrays are reallocated every time.
var groupTokens = new WeakMap()
var groupSeq = 0

function isHTMLElement(target) {
	return target != null && target.nodeType === 1 && typeof target.appendChild === "function"
}

function portal(target, attrs, ...children) {
	if (!isHTMLElement(target)) {
		throw new TypeError("m.portal target must be an HTML Element in the same document.")
	}
	var vnode = hyperscriptVnode(attrs, children)
	if (vnode.attrs == null) vnode.attrs = {}
	vnode.tag = PORTAL_TAG
	vnode.children = Vnode.normalizeChildren(vnode.children)
	// The target travels on `instance`, never in attrs, so it can neither leak
	// into the DOM nor be taken for a lifecycle hook.
	vnode.instance = target
	return vnode
}

portal.tag = PORTAL_TAG
portal.OWN_KEY = OWN_KEY

// ---- render pass -----------------------------------------------------------

portal.beginRender = function(root) {
	currentRoot = root
	touched = []
	groupStack = []
}

portal.endRender = function() {
	var list = touched
	currentRoot = null
	touched = null
	groupStack = null
	for (var i = 0; i < list.length; i++) reflow(list[i])
}

portal.abort = function() {
	currentRoot = null
	touched = null
	groupStack = null
}

// Stable token for the sibling list currently being diffed. When the list
// already existed last render, its token is inherited from the old array.
portal.enterGroup = function(parent, old, vnodes) {
	var token
	if (old != null && groupTokens.has(old)) {
		token = groupTokens.get(old)
	} else if (groupTokens.has(vnodes)) {
		token = groupTokens.get(vnodes)
	} else {
		token = {parent: parent, id: ++groupSeq}
	}
	groupTokens.set(vnodes, token)
	groupStack.push({token: token, vnodes: vnodes})
	return token
}

portal.exitGroup = function() {
	groupStack.pop()
}

// ---- registries ------------------------------------------------------------

function registryFor(target) {
	var byRoot = registries.get(target)
	if (byRoot == null) {
		byRoot = new Map()
		registries.set(target, byRoot)
	}
	return byRoot
}

function rootRegistry(target) {
	var byRoot = registryFor(target)
	var registry = byRoot.get(currentRoot)
	if (registry == null) {
		// groupOrder lists logical-parent tokens in first-seen order; groups
		// maps each token to its live entries.
		registry = {target: target, root: currentRoot, groupOrder: [], groups: new Map()}
		byRoot.set(currentRoot, registry)
	}
	if (touched.indexOf(registry) === -1) touched.push(registry)
	return registry
}

function currentGroup(registry) {
	var frame = groupStack[groupStack.length - 1]
	var token = frame != null ? frame.token : registry.root
	var group = registry.groups.get(token)
	if (group == null) {
		group = new Map()
		registry.groups.set(token, group)
		registry.groupOrder.push(token)
	}
	return {token: token, group: group, frame: frame}
}

function currentIndex(frame, vnode) {
	if (frame == null) return 0
	var index = frame.vnodes.indexOf(vnode)
	return index < 0 ? 0 : index
}

// Portal vnodes are recreated every render, but render.js carries the old
// `state` object onto the new vnode, making it the stable identity of an entry.
function findEntry(vnode) {
	return entryOf.get(vnode) || null
}

portal.findEntry = findEntry

// ---- owned DOM -------------------------------------------------------------

// Materialize the live DOM of an entry. The walk uses the same generation rules
// as the renderer's domFor(): nodes parked by a delayed removal (zombies, a
// different delayedRemoval generation) are skipped, so they are never moved or
// removed along with the live range. Each yielded node is additionally
// verified against the entry, so foreign nodes inside the span cannot be swept.
function collectOwned(entry) {
	var nodes = []
	if (entry.dom == null) return nodes
	for (var dom of domFor(entry)) {
		if (dom[OWN_KEY] === entry) nodes.push(dom)
	}
	return nodes
}

function markRange(entry) {
	if (entry.dom == null) return
	for (var dom of domFor(entry)) dom[OWN_KEY] = entry
}

// Summarize the remote range of a portal from its normalized children, exactly
// like a fragment tracks dom/domSize.
function summarize(vnode) {
	var dom = null, domSize = 0
	var children = vnode.children
	if (children != null) {
		for (var i = 0; i < children.length; i++) {
			var child = children[i]
			if (child != null && child.dom != null) {
				if (dom == null) dom = child.dom
				domSize += child.domSize || 1
			}
		}
	}
	return {dom: dom, domSize: domSize}
}

portal.summarize = summarize

// Physical node directly following an entry's live range in its target. This
// is the insertion anchor while diffing the portal's own children; it may be a
// foreign node, another portal's node or null, all valid insertBefore refs.
portal.anchorAfter = function(entry) {
	var nodes = collectOwned(entry)
	var last = nodes[nodes.length - 1]
	return last == null ? null : last.nextSibling
}

portal.collectOwned = collectOwned

// ---- validation ------------------------------------------------------------

function checkTarget(target, entry) {
	if (target.ownerDocument !== currentRoot.ownerDocument) {
		throw new TypeError("m.portal only supports targets in the same document as the rendered tree.")
	}
	// Reject a target living inside this portal's own range: moving the range
	// into itself would close a DOM cycle.
	if (entry != null) {
		var node = target
		while (node != null) {
			if (node[OWN_KEY] === entry) {
				throw new Error("m.portal target cannot be a node owned by the portal itself (would create a DOM cycle).")
			}
			node = node.parentNode
		}
	}
}

portal.checkTarget = checkTarget

// ---- create / update / remove ----------------------------------------------

portal.attach = function(vnode) {
	var target = vnode.instance
	checkTarget(target, null)
	var registry = rootRegistry(target)
	var info = currentGroup(registry)
	var entry = {
		root: currentRoot,
		state: vnode.state,
		vnode: vnode,
		target: target,
		groupToken: info.token,
		index: currentIndex(info.frame, vnode),
		leaving: false,
		dom: null,
		domSize: 0,
	}
	info.group.set(vnode.state, entry)
	entryOf.set(vnode, entry)
	return entry
}

portal.registerRange = function(entry, vnode) {
	var range = summarize(vnode)
	entry.dom = range.dom
	entry.domSize = range.domSize
	entry.vnode = vnode
	markRange(entry)
	entryOf.set(vnode, entry)
}

// Re-point a portal at another target while keeping its whole subtree alive:
// the live DOM nodes (element identities, component state, event handlers)
// move wholesale, and no child lifecycle is re-run.
portal.relocate = function(entry, oldVnode, newTarget) {
	checkTarget(newTarget, entry)
	var oldRegistry = rootRegistry(entry.target)
	var fragment = newTarget.ownerDocument.createDocumentFragment()
	var nodes = collectOwned(entry)
	for (var i = 0; i < nodes.length; i++) fragment.appendChild(nodes[i])

	var oldGroup = oldRegistry.groups.get(entry.groupToken)
	if (oldGroup != null) oldGroup.delete(entry.state)
	cleanupGroup(oldRegistry, entry.groupToken)

	entry.target = newTarget
	var registry = rootRegistry(newTarget)
	var info = currentGroup(registry)
	entry.groupToken = info.token
	entry.index = currentIndex(info.frame, oldVnode)
	info.group.set(entry.state, entry)
	newTarget.appendChild(fragment)
	return entry
}

portal.updateEntry = function(entry, vnode) {
	var registry = rootRegistry(entry.target)
	var info = currentGroup(registry)
	if (info.token !== entry.groupToken) {
		var oldGroup = registry.groups.get(entry.groupToken)
		if (oldGroup != null) {
			oldGroup.delete(entry.state)
			cleanupGroup(registry, entry.groupToken)
		}
		entry.groupToken = info.token
		info.group.set(entry.state, entry)
	}
	entry.index = currentIndex(info.frame, vnode)
	entry.vnode = vnode
	entryOf.set(vnode, entry)
}

// onbeforeupdate returned false: the subtree is kept untouched, but the entry
// must still follow the new vnode object and its logical position.
portal.keepEntry = function(oldVnode, vnode) {
	var entry = entryOf.get(oldVnode)
	if (entry == null) return
	vnode.instance = oldVnode.instance
	entry.vnode = vnode
	entryOf.set(vnode, entry)
	portal.updateEntry(entry, vnode)
}

portal.markLeaving = function(entry, leaving) {
	entry.leaving = leaving
	if (leaving) rootRegistry(entry.target)
}

// Stamp the entry's owned DOM with a render generation, mirroring what
// tryBlockRemove does for ordinary fragments (whose vnode carries the dom
// directly). A portal vnode reports no local dom, so this has to be done on the
// remote range explicitly. domFor() then treats these nodes as parked zombies
// for the lifetime of the pending onbeforeremove promise.
portal.stampRemoval = function(entry, generation) {
	for (var dom of collectOwned(entry)) delayedRemoval.set(dom, generation)
}

// Recursively tear down portals nested inside a portal's logical subtree.
// Their DOM lives in their own targets, so they must be released independently
// of the parent entry's range.
function removeNestedPortals(vnode, seen) {
	if (vnode == null || typeof vnode.tag !== "string") return
	if (vnode.tag === PORTAL_TAG) {
		var nested = entryOf.get(vnode)
		if (nested != null && seen.indexOf(nested) < 0) {
			seen.push(nested)
			portal.removeOwned(nested)
			portal.detach(nested)
		}
		return
	}
	var children = vnode.children
	if (Array.isArray(children)) {
		for (var i = 0; i < children.length; i++) removeNestedPortals(children[i], seen)
	}
}

// Remove the entry's remote DOM. Only nodes still marked as owned by this entry
// are touched; a foreign node parked inside the span and a zombie belonging to
// a finished delayed removal are both left alone.
portal.removeOwned = function(entry) {
	var seen = [entry]
	if (entry.vnode != null && Array.isArray(entry.vnode.children)) {
		for (var i = 0; i < entry.vnode.children.length; i++) {
			removeNestedPortals(entry.vnode.children[i], seen)
		}
	}
	var nodes = collectOwned(entry)
	for (var i = 0; i < nodes.length; i++) {
		var dom = nodes[i]
		var parent = dom.parentNode
		if (parent != null) parent.removeChild(dom)
	}
	entry.dom = null
	entry.domSize = 0
}

portal.detach = function(entry) {
	var byRoot = registries.get(entry.target)
	if (byRoot == null) return
	var registry = byRoot.get(entry.root)
	if (registry == null) return
	var group = registry.groups.get(entry.groupToken)
	if (group != null) group.delete(entry.state)
	cleanupGroup(registry, entry.groupToken)
	if (registry.groups.size === 0) {
		byRoot.delete(entry.root)
		if (byRoot.size === 0) registries.delete(entry.target)
	}
}

function cleanupGroup(registry, token) {
	var group = registry.groups.get(token)
	if (group != null && group.size === 0) {
		registry.groups.delete(token)
		var index = registry.groupOrder.indexOf(token)
		if (index >= 0) registry.groupOrder.splice(index, 1)
	}
}

// ---- ordering --------------------------------------------------------------

// Index of a node among its parent's children, without relying on Array
// methods that a real NodeList does not provide.
function domIndex(parent, dom) {
	var child = parent.firstChild
	for (var i = 0; child != null; i++) {
		if (child === dom) return i
		child = child.nextSibling
	}
	return -1
}

// Place this root's portal ranges in logical order (parent group first-seen
// order, then sibling index within the group). Static nodes and nodes owned by
// other application roots are never used as anchors and never move; they keep
// their place between the ranges this root owns.
function reflow(registry) {
	var flat = []
	for (var g = 0; g < registry.groupOrder.length; g++) {
		var group = registry.groups.get(registry.groupOrder[g])
		if (group == null) continue
		var ordered = []
		for (var entry of group.values()) {
			if (!entry.leaving) ordered.push(entry)
		}
		ordered.sort(function(a, b) { return a.index - b.index })
		for (var i = 0; i < ordered.length; i++) flat.push(ordered[i])
	}
	var positioned = []
	for (var i = 0; i < flat.length; i++) {
		if (flat[i].dom != null) positioned.push(flat[i])
	}
	// Fast path: if the owned ranges already appear in logical order, leave the
	// target alone. This keeps foreign nodes parked between ranges exactly where
	// they are instead of dragging them around with no-op reinsertions.
	var inOrder = true
	var previousIndex = -1
	for (var i = 0; i < positioned.length; i++) {
		var currentIndex = domIndex(registry.target, positioned[i].dom)
		if (currentIndex < previousIndex) {
			inOrder = false
			break
		}
		previousIndex = currentIndex
	}
	if (inOrder) return
	for (var i = flat.length - 1; i >= 0; i--) {
		var entry = flat[i]
		if (entry.dom == null) continue
		var anchor = null
		for (var j = i + 1; j < flat.length; j++) {
			if (flat[j].dom != null) {
				anchor = flat[j].dom
				break
			}
		}
		var nodes = collectOwned(entry)
		if (nodes.length === 1) {
			registry.target.insertBefore(nodes[0], anchor)
		} else if (nodes.length > 1) {
			var fragment = registry.target.ownerDocument.createDocumentFragment()
			for (var k = 0; k < nodes.length; k++) fragment.appendChild(nodes[k])
			registry.target.insertBefore(fragment, anchor)
		}
	}
}

module.exports = portal
