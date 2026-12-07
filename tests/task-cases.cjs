"use strict"

// Task cases for the revocable `onbeforeremove` departure.
//
// `onbeforeremove` return-value contract (see render/render.js):
//   - no return value / `undefined`: the vnode is removed immediately
//   - a thenable (e.g. a Promise): the original delayed-removal semantics are
//     kept exactly as before; the vnode stays in the DOM until the promise
//     settles, and it cannot be reclaimed while waiting
//   - `{finished: Promise, cancel: Function}`: an explicit, cancellable
//     departure. While it is still pending, a vnode with the same key and
//     component type re-rendered under the same DOM parent reclaims the live
//     instance and its DOM group: `cancel` is invoked once, the old `finished`
//     becomes inert (on success or failure) and the instance is updated with
//     the new attrs. Any other return shape is treated like a plain promise.

const m = require("../render/hyperscript")
const makeDOM = require("../test-utils/domMock")
const makeRender = require("../render/render")

const tick = function () { return new Promise(function (resolve) { setImmediate(resolve) }) }

// Original behaviour: a Promise returned from `onbeforeremove` delays removal
// until it settles, and a hook returning nothing still removes synchronously.
async function normal(c) {
	const window = makeDOM()
	const render = makeRender()
	const root = window.document.createElement("main")

	let removed = 0
	let finish
	const pending = new Promise(function (resolve) { finish = resolve })
	const Delayed = {
		onremove: function () { removed++ },
		onbeforeremove: function () { return pending },
		view: function (vnode) { return m("div", {key: "d"}, vnode.attrs.label) },
	}

	const first = m(Delayed, {key: "panel", label: "one"})
	render(root, [first])
	const oldNode = root.firstChild
	c.equal(root.childNodes.length, 1, "component renders its node")

	render(root, [])
	c.equal(root.childNodes.length, 1, "a pending Promise departure keeps the DOM")
	c.same(root.firstChild, oldNode, "the exiting node is the original one")
	c.equal(removed, 0, "onremove waits for the Promise")

	finish()
	await tick()
	c.equal(root.childNodes.length, 0, "the node is removed once the Promise settles")
	c.equal(removed, 1, "onremove fires exactly once after settlement")

	// A hook that returns no value still removes synchronously.
	let immediateRemovals = 0
	const Immediate = {
		onremove: function () { immediateRemovals++ },
		onbeforeremove: function () {},
		view: function () { return m("div", {key: "d"}, "two") },
	}
	render(root, [m(Immediate, {key: "panel"})])
	render(root, [])
	c.equal(root.childNodes.length, 0, "no return value means immediate removal")
	c.equal(immediateRemovals, 1, "immediate removal still runs onremove")
}

// Same-key fragment recovery while the cancellable departure is pending,
// repositioning of the whole multi-root group, and a later independent removal.
async function interaction(c) {
	const window = makeDOM()
	const render = makeRender()
	const root = window.document.createElement("main")

	let cancels = 0, departures = 0, removals = 0
	let finishFirst, finishSecond
	const Panel = {
		onremove: function () { removals++ },
		onbeforeremove: function () {
			departures++
			const finished = new Promise(function (resolve) {
				if (departures === 1) finishFirst = resolve
				else finishSecond = resolve
			})
			return {finished: finished, cancel: function () { cancels++ }}
		},
		view: function (vnode) {
			// two root nodes: the recovered DOM group spans both of them
			return [m("i", vnode.attrs.label), m("b", "tail")]
		},
	}
	// Neighbour on the legacy Promise path: it keeps exiting independently.
	let finishNeighbour
	const neighbourDone = new Promise(function (resolve) { finishNeighbour = resolve })
	const Neighbour = {
		onbeforeremove: function () { return neighbourDone },
		view: function () { return m("span", {key: "s"}, "neighbour") },
	}
	const Static = {
		view: function () { return m("p", {key: "p"}, "static") },
	}

	const first = m(Panel, {key: "panel", label: "before"})
	render(root, [first, m(Neighbour, {key: "neighbour"})])
	const firstNode = root.childNodes[0]
	const secondNode = root.childNodes[1]
	const neighbourNode = root.childNodes[2]
	const oldState = first.state
	c.equal(root.childNodes.length, 3, "fragment contributes two roots plus the neighbour")

	// Both leave in the same render; the panel's departure is cancellable.
	render(root, [])
	c.equal(root.childNodes.length, 3, "exiting nodes linger while their departures run")
	c.equal(departures, 1, "the first departure has started")

	// Reopen the panel behind a new static sibling while the neighbour is
	// still exiting.
	const second = m(Panel, {key: "panel", label: "after"})
	render(root, [m(Static, {key: "static"}), second])

	c.equal(cancels, 1, "recovery cancels the pending departure exactly once")
	c.equal(departures, 1, "recovery does not start another departure")
	c.same(second.state, oldState, "the component instance is reused")
	c.equal(root.childNodes.length, 4, "no extra DOM is created for the recovered panel")
	c.same(root.childNodes[2], firstNode, "first fragment root is reused")
	c.same(root.childNodes[3], secondNode, "second fragment root is reused and stays adjacent")
	c.same(root.childNodes[0], neighbourNode, "the still-exiting neighbour is not carried away")
	c.equal(root.childNodes[1].nodeName, "P", "the new static sibling precedes the recovered group")
	c.equal(firstNode.firstChild.nodeValue, "after", "the reused instance is updated with new attrs")
	c.equal(removals, 0, "recovery never runs onremove")

	// The legacy neighbour finishes on its own and disappears without touching
	// the recovered fragment group.
	finishNeighbour()
	await tick()
	c.equal(root.childNodes.length, 3, "only the neighbour leaves when its Promise settles")
	c.same(root.childNodes[1], firstNode, "fragment group keeps its nodes and slot")
	c.same(root.childNodes[2], secondNode, "fragment group stays contiguous")

	// Removing the recovered component starts a brand-new, independent cycle.
	render(root, [])
	c.equal(departures, 2, "a second departure cycle begins")
	c.equal(cancels, 1, "the new cycle is not confused with the cancelled one")
	c.equal(root.childNodes.length, 2, "the new departure retains the two fragment roots")
	c.same(root.childNodes[0], firstNode, "the retained roots are still the original DOM")
	c.same(root.childNodes[1], secondNode, "both roots survive together through the new departure")

	finishSecond()
	await tick()
	c.equal(removals, 1, "the new cycle removes the instance once")
	c.equal(root.childNodes.length, 0, "the fragment roots are removed together")

	// The first cycle's completion arriving this late must be fully inert.
	finishFirst()
	await tick()
	c.equal(removals, 1, "an obsolete completion never calls onremove again")
	c.equal(root.childNodes.length, 0, "an obsolete completion cannot delete anything")

	// Both the component-state hook and the attrs hook take part in the same
	// departure: each `cancel` is invoked once and either descriptor's late
	// `finished` is inert once the instance is restored.
	const dualRoot = window.document.createElement("div")
	let stateCancels = 0, attrsCancels = 0, dualRemoves = 0
	let finishState, finishAttrs
	const Dual = {
		onremove: function () { dualRemoves++ },
		onbeforeremove: function () {
			return {
				finished: new Promise(function (resolve) { finishState = resolve }),
				cancel: function () { stateCancels++ },
			}
		},
		view: function () { return m("em", {key: "e"}, "dual") },
	}
	const attrsHook = {
		onbeforeremove: function () {
			return {
				finished: new Promise(function (resolve) { finishAttrs = resolve }),
				cancel: function () { attrsCancels++ },
			}
		},
	}
	const dualFirst = m(Dual, {key: "dual", onbeforeremove: attrsHook.onbeforeremove})
	render(dualRoot, [dualFirst])
	const dualState = dualFirst.state
	const dualDom = dualRoot.firstChild
	render(dualRoot, [])
	const dualSecond = m(Dual, {key: "dual"})
	render(dualRoot, [dualSecond])
	c.equal(stateCancels, 1, "the component-state cancel runs once")
	c.equal(attrsCancels, 1, "the attrs cancel runs once")
	c.same(dualSecond.state, dualState, "both hooks still share the one recovered instance")
	c.same(dualRoot.firstChild, dualDom, "both hooks still share the one DOM node")
	finishState()
	await tick()
	finishAttrs()
	await tick()
	c.equal(dualRemoves, 0, "neither late finished tears down the recovered instance")
	c.same(dualRoot.firstChild, dualDom, "the node survives both obsolete completions")
}

// Failure handling: an obsolete `finished` resolving or rejecting after
// recovery must not tear down the restored instance, and a same key with a
// different component type (or a different parent) cannot borrow the state.
async function failure(c) {
	const window = makeDOM()
	const render = makeRender()
	const root = window.document.createElement("main")

	// --- late fulfilment after recovery ---
	let cancels = 0, removals = 0
	let finishLate
	const Panel = {
		onremove: function () { removals++ },
		onbeforeremove: function () {
			return {
				finished: new Promise(function (resolve) { finishLate = resolve }),
				cancel: function () { cancels++ },
			}
		},
		view: function (vnode) { return m("div", {key: "d"}, vnode.attrs.label) },
	}
	const first = m(Panel, {key: "panel", label: "one"})
	render(root, [first])
	const oldState = first.state
	const oldDom = root.firstChild
	render(root, [])
	const second = m(Panel, {key: "panel", label: "two"})
	render(root, [second])
	c.equal(cancels, 1, "the departure is cancelled on recovery")
	c.same(second.state, oldState, "the instance is restored")
	c.same(root.firstChild, oldDom, "the DOM node is restored")

	finishLate()
	await tick()
	c.equal(removals, 0, "a late fulfilled completion cannot remove the restored instance")
	c.same(root.firstChild, oldDom, "the restored node survives the old completion")
	c.equal(oldDom.firstChild.nodeValue, "two", "restored node keeps the updated attrs")

	// --- late rejection after recovery ---
	const rejectRoot = window.document.createElement("aside")
	let rejectLate
	const Fragile = {
		onremove: function () { removals++ },
		onbeforeremove: function () {
			return {
				finished: new Promise(function (_, reject) { rejectLate = reject }),
				cancel: function () {},
			}
		},
		view: function () { return [m("i", "fragile"), m("b", "end")] },
	}
	let unhandled = 0
	const onUnhandled = function () { unhandled++ }
	process.on("unhandledRejection", onUnhandled)

	const fragileFirst = m(Fragile, {key: "fragile"})
	render(rejectRoot, [fragileFirst])
	const fragileNodes = [fragileFirst.instance.children[0].dom, fragileFirst.instance.children[1].dom]
	render(rejectRoot, [])
	const fragileSecond = m(Fragile, {key: "fragile"})
	render(rejectRoot, [fragileSecond])
	rejectLate(new Error("exit animation failed"))
	await tick()
	await tick()
	process.off("unhandledRejection", onUnhandled)

	c.equal(unhandled, 0, "a rejected obsolete departure is swallowed, not rethrown")
	c.equal(removals, 0, "a late rejected completion cannot call onremove")
	c.same(rejectRoot.childNodes[0], fragileNodes[0], "rejected completion cannot delete the first root")
	c.same(rejectRoot.childNodes[1], fragileNodes[1], "rejected completion cannot delete the second root")

	// --- same key, different component type: no recovery ---
	const otherWindow = makeDOM()
	const otherRender = makeRender()
	const otherRoot = otherWindow.document.createElement("main")
	let otherCancels = 0
	let finishOld
	const One = {
		oninit: function () { this.kind = "one" },
		onbeforeremove: function () {
			return {
				finished: new Promise(function (resolve) { finishOld = resolve }),
				cancel: function () { otherCancels++ },
			}
		},
		view: function () { return m("div", {key: "d"}, "one") },
	}
	const Two = {
		oninit: function () { this.kind = "two" },
		view: function () { return m("div", {key: "d"}, "two") },
	}
	const oneVnode = m(One, {key: "shared"})
	otherRender(otherRoot, [oneVnode])
	const oneState = oneVnode.state
	const oneDom = otherRoot.firstChild
	otherRender(otherRoot, [])
	const twoVnode = m(Two, {key: "shared"})
	otherRender(otherRoot, [twoVnode])

	c.equal(otherCancels, 0, "a different component type must not cancel the old departure")
	c.different(twoVnode.state, oneState, "a different component type builds a fresh instance")
	c.check(twoVnode.state.kind === "two", "the fresh instance belongs to the new component")
	c.equal(otherRoot.childNodes.length, 2, "the old exiting node remains while the new one is created")
	c.different(otherRoot.childNodes[1], oneDom, "the new component gets its own DOM node")

	finishOld()
	await tick()
	c.equal(otherRoot.childNodes.length, 1, "the old departure still completes its own removal")
	c.different(otherRoot.firstChild, oneDom, "only the new component's node remains")
	c.equal(otherRoot.firstChild.firstChild.nodeValue, "two", "the surviving node is the new one")

	// --- same key and type, but a different parent container: no recovery ---
	let containerCancels = 0
	let finishContainer
	const Container = {
		onbeforeremove: function () {
			return {
				finished: new Promise(function (resolve) { finishContainer = resolve }),
				cancel: function () { containerCancels++ },
			}
		},
		view: function (vnode) { return m("div", {key: "d"}, vnode.attrs.label) },
	}
	const rootA = otherWindow.document.createElement("section")
	const rootB = otherWindow.document.createElement("section")
	const aVnode = m(Container, {key: "panel", label: "a"})
	otherRender(rootA, [aVnode])
	const aState = aVnode.state
	otherRender(rootA, [])
	const bVnode = m(Container, {key: "panel", label: "b"})
	otherRender(rootB, [bVnode])

	c.equal(containerCancels, 0, "another parent container cannot cancel the departure")
	c.different(bVnode.state, aState, "another parent container cannot borrow the instance")
	c.check(rootA.childNodes.length === 1 && rootB.childNodes.length === 1,
		"each container keeps its own DOM")
	finishContainer()
	await tick()
	c.equal(rootA.childNodes.length, 0, "the original container's departure still finishes")
}

module.exports = {normal: normal, interaction: interaction, failure: failure}
