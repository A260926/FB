"use strict"

const test = require("node:test")
const assert = require("node:assert/strict")
const m = require("../hyperscript")
const makeRender = require("../render/render")
const makeMount = require("../api/mount-redraw")
const domMock = require("../test-utils/domMock")
const throttleMock = require("../test-utils/throttleMock")

function setup() {
	const window = domMock()
	const document = window.document
	const render = makeRender()
	return {window, document, render}
}

// Flush the microtask chain used by onbeforeremove promises, without timers.
const flushMicrotasks = () => Promise.resolve().then(() => Promise.resolve()).then(() => Promise.resolve())

function texts(node) {
	return node.childNodes.map(function(child) {
		return child.nodeType === 3 ? "#text:" + child.nodeValue : child.nodeName + ":" + (child.firstChild ? child.firstChild.nodeValue : "")
	})
}

test("portal renders into the target and adds no wrapper element in the logical tree", () => {
	const {document, render} = setup()
	const root = document.createElement("div")
	const target = document.createElement("div")
	target.appendChild(document.createTextNode("STATIC"))

	render(root, m("section", m.portal(target, {key: "p"}, m("p", "a"), m("p", "b"))))

	assert.equal(root.childNodes.length, 1)
	assert.equal(root.firstChild.childNodes.length, 0)
	assert.deepEqual(texts(target), ["#text:STATIC", "P:a", "P:b"])
})

test("empty and multi-node portals keep independent ranges and update in place", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")

	render(root, [
		m.portal(target, {key: "empty"}),
		m.portal(target, {key: "multi"}, m("u", "x"), m("u", "y")),
	])
	assert.deepEqual(texts(target), ["U:x", "U:y"])
	assert.equal(root.childNodes.length, 0)

	// The empty portal gains nodes; the multi portal loses one.
	render(root, [
		m.portal(target, {key: "empty"}, m("i", "z")),
		m.portal(target, {key: "multi"}, m("u", "x")),
	])
	assert.deepEqual(texts(target), ["I:z", "U:x"])

	// Back to an empty range: its nodes disappear but the neighboring range is untouched.
	render(root, [
		m.portal(target, {key: "empty"}),
		m.portal(target, {key: "multi"}, m("u", "x")),
	])
	assert.deepEqual(texts(target), ["U:x"])
})

test("keyed sibling portals sharing a target reorder remote content without moving foreign nodes", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const foreign = document.createElement("span")
	target.appendChild(foreign)
	const root = document.createElement("div")

	function view(swap) {
		const a = m.portal(target, {key: "a"}, m("em", "A"))
		const b = m.portal(target, {key: "b"}, m("em", "B"), m("em", "C"))
		return swap ? [b, a] : [a, b]
	}

	render(root, view(false))
	assert.deepEqual(texts(target), ["SPAN:", "EM:A", "EM:B", "EM:C"])

	render(root, view(true))
	// The whole multi-node range of B moves ahead of A; the foreign SPAN stays first.
	assert.deepEqual(texts(target), ["SPAN:", "EM:B", "EM:C", "EM:A"])
	assert.equal(target.childNodes[0], foreign)

	render(root, view(false))
	assert.deepEqual(texts(target), ["SPAN:", "EM:A", "EM:B", "EM:C"])
})

test("a foreign node parked between two ranges is never adopted when the ranges swap", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")
	const foreign = document.createElement("hr")

	render(root, [
		m.portal(target, {key: "a"}, m("em", "A")),
	])
	target.appendChild(foreign)
	render(root, [
		m.portal(target, {key: "a"}, m("em", "A")),
		m.portal(target, {key: "b"}, m("em", "B")),
	])
	assert.deepEqual(texts(target), ["EM:A", "HR:", "EM:B"])

	render(root, [
		m.portal(target, {key: "b"}, m("em", "B")),
		m.portal(target, {key: "a"}, m("em", "A")),
	])
	// The HR still belongs to nobody: it is never removed or adopted, while the
	// two owned ranges end up in the new logical order (B before A).
	const nodes = target.childNodes
	assert.equal(nodes.indexOf(foreign) >= 0, true)
	assert.equal(nodes.filter(function(n) { return n === foreign }).length, 1)
	const values = texts(target).filter(function(t) { return t !== "HR:" })
	assert.deepEqual(values, ["EM:B", "EM:A"])
})

test("an empty portal keeps its logical slot when keyed ranges are reordered", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")

	function view(swap) {
		const a = m.portal(target, {key: "a"}, m("p", "A"))
		const empty = m.portal(target, {key: "empty"})
		const b = m.portal(target, {key: "b"}, m("p", "B"))
		return swap ? [b, empty, a] : [a, empty, b]
	}

	render(root, view(false))
	assert.deepEqual(texts(target), ["P:A", "P:B"])
	render(root, view(true))
	assert.deepEqual(texts(target), ["P:B", "P:A"])
	render(root, [
		m.portal(target, {key: "b"}, m("p", "B")),
		m.portal(target, {key: "empty"}, m("p", "E")),
		m.portal(target, {key: "a"}, m("p", "A")),
	])
	assert.deepEqual(texts(target), ["P:B", "P:E", "P:A"])
})

test("portals in one logical parent can fan out into different targets", () => {
	const {document, render} = setup()
	const t1 = document.createElement("div")
	const t2 = document.createElement("div")
	const root = document.createElement("div")

	render(root, [
		m.portal(t1, {key: "a"}, m("p", "A1")),
		m.portal(t2, {key: "b"}, m("p", "B1")),
	])
	assert.deepEqual(texts(t1), ["P:A1"])
	assert.deepEqual(texts(t2), ["P:B1"])
	assert.equal(root.childNodes.length, 0)

	render(root, [
		m.portal(t2, {key: "a"}, m("p", "A1")),
		m.portal(t1, {key: "b"}, m("p", "B1")),
	])
	assert.deepEqual(texts(t1), ["P:B1"])
	assert.deepEqual(texts(t2), ["P:A1"])
})

test("a portal mixed with ordinary keyed elements leaves the local DOM to the elements", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")

	function view(swap) {
		const box = m("div", {key: "box"}, "box")
		const gate = m.portal(target, {key: "gate"}, m("p", "remote"))
		return swap ? [gate, box] : [box, gate]
	}

	render(root, view(false))
	assert.deepEqual(texts(root), ["DIV:box"])
	assert.deepEqual(texts(target), ["P:remote"])

	render(root, view(true))
	assert.deepEqual(texts(root), ["DIV:box"])
	assert.deepEqual(texts(target), ["P:remote"])
})

test("changing target preserves state, element identity and handlers and only fires onupdate", () => {
	const {document, render} = setup()
	const a = document.createElement("div")
	const b = document.createElement("div")
	const root = document.createElement("div")
	const hooks = {oninit: 0, oncreate: 0, onupdate: 0}
	const clicks = {n: 0}
	const Component = {
		oninit() { hooks.oninit++ },
		oncreate() { hooks.oncreate++ },
		onupdate() { hooks.onupdate++ },
		view(v) { return m("button", {onclick() { clicks.n++ }}, v.attrs.label) },
	}

	render(root, [m.portal(a, {key: "k"}, m(Component, {label: "one"}))])
	const button = a.firstChild
	assert.equal(hooks.oninit, 1)
	assert.equal(hooks.oncreate, 1)

	render(root, [m.portal(b, {key: "k"}, m(Component, {label: "two"}))])
	assert.equal(a.childNodes.length, 0)
	assert.equal(b.firstChild, button)
	assert.equal(button.firstChild.nodeValue, "two")
	assert.deepEqual(hooks, {oninit: 1, oncreate: 1, onupdate: 1})

	// The surviving element keeps its original event handler.
	button.dispatchEvent({type: "click"})
	assert.equal(clicks.n, 1)

	// Child insertion, removal and keyed reordering keep working after the move.
	render(root, [m.portal(b, {key: "k"},
		m(Component, {key: "c", label: "two"}),
		m("span", {key: "s"}, "S"),
	)])
	render(root, [m.portal(b, {key: "k"},
		m("span", {key: "s"}, "S"),
		m(Component, {key: "c", label: "three"}),
	)])
	assert.deepEqual(texts(b), ["SPAN:S", "BUTTON:three"])
	render(root, [m.portal(b, {key: "k"}, m("span", {key: "s"}, "S"))])
	assert.deepEqual(texts(b), ["SPAN:S"])
})

test("portal attrs support key and the normal lifecycle hooks", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")
	const calls = []

	render(root, m.portal(target, {
		key: "p",
		oninit() { calls.push("init") },
		oncreate() { calls.push("create") },
		onupdate() { calls.push("update") },
		onremove() { calls.push("remove") },
	}, m("p", "x")))
	assert.deepEqual(calls, ["init", "create"])

	render(root, m.portal(target, {
		key: "p",
		oninit() { calls.push("init") },
		oncreate() { calls.push("create") },
		onupdate() { calls.push("update") },
		onremove() { calls.push("remove") },
	}, m("p", "y")))
	assert.deepEqual(calls, ["init", "create", "update"])

	render(root, [])
	assert.deepEqual(calls, ["init", "create", "update", "remove"])
	assert.equal(target.childNodes.length, 0)
})

test("onbeforeupdate=false keeps the remote subtree and its entry intact", () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")

	render(root, m.portal(target, {key: "p"}, m("p", "first")))
	render(root, m.portal(target, {key: "p", onbeforeupdate() { return false }}, m("p", "second")))
	assert.deepEqual(texts(target), ["P:first"])

	// A later, allowed update still diffs normally.
	render(root, m.portal(target, {key: "p"}, m("p", "third")))
	assert.deepEqual(texts(target), ["P:third"])
})

test("event-triggered redraw uses the owning app scheduler and never touches the target's own app", () => {
	const {document, render} = setup()
	const clock = throttleMock()
	const app = makeMount(render, clock.schedule, {error(e) { throw e }})

	// The target itself is an application root with its own content.
	const target = document.createElement("div")
	const targetRoot = document.createElement("div")
	const otherClock = throttleMock()
	const otherApp = makeMount(render, otherClock.schedule, {error(e) { throw e }})
	otherApp.mount(target, {view() { return m("h1", "target-owned") }})

	const portalRoot = document.createElement("div")
	let count = 0
	app.mount(portalRoot, {
		view() {
			return m.portal(target, {key: "p"}, m("button", {onclick() { count++ }}, String(count)))
		},
	})
	assert.deepEqual(texts(target), ["H1:target-owned", "BUTTON:0"])

	const button = target.childNodes[target.childNodes.length - 1]
	button.dispatchEvent({type: "click"})
	assert.equal(count, 1)
	assert.equal(clock.queueLength(), 1)
	assert.equal(otherClock.queueLength(), 0)
	clock.fire()
	assert.deepEqual(texts(target), ["H1:target-owned", "BUTTON:1"])

	// Unmounting the portal app releases only its own remote node.
	app.mount(portalRoot, null)
	assert.deepEqual(texts(target), ["H1:target-owned"])
	otherApp.mount(targetRoot, null)
	assert.deepEqual(texts(target), ["H1:target-owned"])
})

test("delayed removal waits for onbeforeremove while sibling portals keep updating and sorting", async () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")
	let release
	const gate = new Promise(function(resolve) { release = resolve })
	let removed = 0

	render(root, [
		m.portal(target, {key: "a", onbeforeremove() { return gate }, onremove() { removed++ }}, m("em", "A")),
		m.portal(target, {key: "b"}, m("em", "B")),
	])

	// Remove A (delayed), update B and add C ahead of it.
	render(root, [
		m.portal(target, {key: "c"}, m("em", "C")),
		m.portal(target, {key: "b"}, m("em", "B2")),
	])
	assert.equal(removed, 0)
	assert.ok(texts(target).includes("EM:A"))
	assert.deepEqual(texts(target).filter(function(t) { return t !== "EM:A" }), ["EM:C", "EM:B2"])

	// A brand new same-key instance must not be confused with the exiting one.
	render(root, [
		m.portal(target, {key: "c"}, m("em", "C")),
		m.portal(target, {key: "b"}, m("em", "B2")),
		m.portal(target, {key: "a"}, m("em", "A-new")),
	])
	const before = texts(target)
	assert.ok(before.includes("EM:A"))
	assert.ok(before.includes("EM:A-new"))

	release()
	await gate
	await flushMicrotasks()

	const after = texts(target)
	assert.ok(!after.includes("EM:A"))
	assert.ok(after.includes("EM:A-new"))
	assert.deepEqual(after.filter(function(t) { return t === "EM:C" || t === "EM:B2" }), ["EM:C", "EM:B2"])
	assert.equal(removed, 1)
})

test("delayed removal of a logical ancestor defers and then releases the portal content", async () => {
	const {document, render} = setup()
	const target = document.createElement("div")
	const root = document.createElement("div")
	let release
	const gate = new Promise(function(resolve) { release = resolve })

	render(root, [m("div", {key: "wrap", onbeforeremove() { return gate }},
		m.portal(target, {key: "p"}, m("p", "remote")))])
	assert.deepEqual(texts(target), ["P:remote"])

	// Removing the wrapper runs its onbeforeremove; the nested portal's remote
	// content must stay until the ancestor's delayed removal completes.
	render(root, [])
	await flushMicrotasks()
	assert.deepEqual(texts(target), ["P:remote"])

	release()
	await gate
	await flushMicrotasks()
	assert.deepEqual(texts(target), [])
	assert.equal(root.childNodes.length, 0)
})

test("different app roots sharing a target keep independent ownership, order and same-name keys", () => {
	const {document, render} = setup()
	const clock = throttleMock()
	const app1 = makeMount(render, clock.schedule, {error(e) { throw e }})
	const app2 = makeMount(render, clock.schedule, {error(e) { throw e }})

	const shared = document.createElement("div")
	shared.appendChild(document.createTextNode("STAT"))
	const root1 = document.createElement("div")
	const root2 = document.createElement("div")

	app1.mount(root1, {view() { return m.portal(shared, {key: "k"}, m("p", "one")) }})
	app2.mount(root2, {view() { return m.portal(shared, {key: "k"}, m("p", "two")) }})
	assert.deepEqual(texts(shared), ["#text:STAT", "P:one", "P:two"])

	// Same key in the other root must not merge or remove either range.
	app2.mount(root2, {view() { return m.portal(shared, {key: "k"}, m("p", "two-updated")) }})
	assert.deepEqual(texts(shared), ["#text:STAT", "P:one", "P:two-updated"])

	app1.mount(root1, null)
	assert.deepEqual(texts(shared), ["#text:STAT", "P:two-updated"])
	app2.mount(root2, null)
	assert.deepEqual(texts(shared), ["#text:STAT"])
})

test("unmounting an app root cleans remote content, events and placeholders but preserves the target's other nodes", () => {
	const {document, render} = setup()
	const clock = throttleMock()
	const app = makeMount(render, clock.schedule, {error(e) { throw e }})
	const target = document.createElement("div")
	target.appendChild(document.createElement("aside"))
	const root = document.createElement("div")

	app.mount(root, {
		view() {
			return m("section",
				m.portal(target, {key: "p"}, m("button", {onclick() {}}, "x"), m("button", "y")),
			)
		},
	})
	assert.equal(target.childNodes.length, 3)
	app.mount(root, null)
	assert.equal(root.childNodes.length, 0)
	assert.deepEqual(texts(target), ["ASIDE:"])
})

test("nested portals are released when their logical ancestor is removed", () => {
	const {document, render} = setup()
	const outer = document.createElement("div")
	const inner = document.createElement("div")
	const root = document.createElement("div")

	render(root, m("div",
		m.portal(outer, {key: "outer"},
			m("p", {key: "o"}, "o"),
			m.portal(inner, {key: "inner"}, m("span", {key: "i"}, "i")),
		),
	))
	assert.deepEqual(texts(outer), ["P:o"])
	assert.deepEqual(texts(inner), ["SPAN:i"])

	render(root, [])
	assert.deepEqual(texts(outer), [])
	assert.deepEqual(texts(inner), [])
})

test("invalid targets fail with explicit errors and never create a DOM cycle", () => {
	const {document, render} = setup()
	const root = document.createElement("div")

	assert.throws(() => m.portal(null, {}, m("p")), /HTML Element/)
	assert.throws(() => m.portal(document.createTextNode("x"), {}, m("p")), /HTML Element/)

	// A second document simulates a cross-document target.
	const otherDocument = domMock().document
	const foreign = otherDocument.createElement("div")
	assert.throws(() => render(root, m.portal(foreign, {key: "p"}, m("p"))), /same document/)
	assert.equal(foreign.childNodes.length, 0)

	// Self-cycle: repointing the same live portal at a node inside its own range.
	const target = document.createElement("div")
	let owned
	render(root, [m.portal(target, {key: "p"}, m("div", {oncreate(v) { owned = v.dom }}, "x"))])
	assert.ok(owned)
	assert.throws(
		() => render(root, [m.portal(owned, {key: "p"}, m("div", "y"))]),
		/cycle/,
	)
	// Nothing was moved before the error: the original subtree is still intact.
	assert.deepEqual(texts(target), ["DIV:x"])
	assert.equal(owned.parentNode, target)
})

test("ordinary elements and fragments keep their existing diff behavior", () => {
	const {document, render} = setup()
	const root = document.createElement("div")

	render(root, m.fragment({key: "f"}, m("div", "a"), m("div", "b")))
	assert.deepEqual(texts(root), ["DIV:a", "DIV:b"])

	const first = root.firstChild
	render(root, [
		m.fragment({key: "f"}, m("div", "a2"), m("div", "b")),
		m("span", {key: "s"}, "c"),
	])
	assert.equal(root.firstChild, first)
	assert.deepEqual(texts(root), ["DIV:a2", "DIV:b", "SPAN:c"])
})
