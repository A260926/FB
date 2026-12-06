"use strict"

var o = require("ospec")
var domMock = require("../../test-utils/domMock")
var throttleMocker = require("../../test-utils/throttleMock")
var mountRedraw = require("../../api/mount-redraw")
var coreRenderer = require("../../render/render")
var h = require("../../render/hyperscript")
var fragment = require("../../render/fragment")

function wait(ms) {
	return new Promise(function(resolve) { setTimeout(resolve, ms) })
}
function deferred() {
	var d = {}
	d.promise = new Promise(function(resolve, reject) {
		d.resolve = resolve
		d.reject = reject
	})
	return d
}
function clickEvent($window) {
	var e = $window.document.createEvent("MouseEvents")
	e.initEvent("click", true, true)
	return e
}
function listenerCount(dom, type) {
	type = type || "click"
	return dom._events && dom._events[type] ? dom._events[type].handlers.length : 0
}
// A component whose `onbeforeremove` waits on a manually controlled promise,
// with an `onremove` spy and a click handler so listener release is observable
// through the domMock event map.
function stuckComponent(label) {
	var d = deferred()
	var removeSpy = o.spy()
	var clickSpy = o.spy()
	var comp = {
		label: label,
		view: function() {
			return h("div", {class: label, "data-label": label, onclick: clickSpy}, label)
		},
		onbeforeremove: function() { return d.promise },
		onremove: removeSpy
	}
	return {comp: comp, d: d, removeSpy: removeSpy, clickSpy: clickSpy}
}

o.spec("mount exit budget", function() {
	var $window, render, m, consoleMock, throttle, root, trackedRoots

	o.beforeEach(function() {
		$window = domMock()
		consoleMock = {error: o.spy(), warn: o.spy()}
		throttle = throttleMocker()
		render = coreRenderer($window)
		m = mountRedraw(render, throttle.schedule, consoleMock)
		root = $window.document.createElement("div")
		trackedRoots = [root]
	})

	o.afterEach(function() {
		for (var i = 0; i < trackedRoots.length; i++) {
			try { m.mount(trackedRoots[i], null) } catch (e) { /* already gone */ }
		}
	})

	function newRoot() {
		var el = $window.document.createElement("div")
		trackedRoots.push(el)
		return el
	}

	o.spec("configuration", function() {
		o("keeps waiting forever when no budget is configured", function() {
			o.timeout(10000)
			var fixture = stuckComponent("no-budget")
			m.mount(root, fixture.comp)
			var oldDom = root.firstChild

			m.mount(root, null)

			// No timer-based convergence exists: the zombie DOM and the
			// listener stay in place until the hook promise settles.
			return wait(70).then(function() {
				o(root.childNodes.length).equals(1)
				o(root.firstChild).equals(oldDom)
				o(oldDom.parentNode).equals(root)
				o(fixture.removeSpy.callCount).equals(0)
				o(listenerCount(oldDom)).equals(1)
				o(consoleMock.warn.callCount).equals(0)
				o(consoleMock.error.callCount).equals(0)

				fixture.d.resolve()
				return wait(0)
			}).then(function() {
				o(root.childNodes.length).equals(0)
				o(oldDom.parentNode).equals(null)
				o(fixture.removeSpy.callCount).equals(1)
			})
		})

		o("accepts a numeric budget and reports through console.warn by default", function() {
			o.timeout(10000)
			var fixture = stuckComponent("numeric")
			m.mount(root, fixture.comp, 20)
			var oldDom = root.firstChild

			m.mount(root, null)

			return wait(80).then(function() {
				o(root.childNodes.length).equals(0)
				o(oldDom.parentNode).equals(null)
				o(fixture.removeSpy.callCount).equals(1)
				o(listenerCount(oldDom)).equals(0)
				o(consoleMock.warn.callCount).equals(1)
				o(String(consoleMock.warn.calls[0].args[0]).indexOf("exit budget") >= 0).equals(true)
				// The late settlement must not undo or repeat anything.
				fixture.d.resolve()
				return wait(0)
			}).then(function() {
				o(fixture.removeSpy.callCount).equals(1)
				o(listenerCount(oldDom)).equals(0)
			})
		})

		o("accepts the `budget` option alias with an onExitTimeout reporter", function() {
			o.timeout(10000)
			var reports = []
			var fixture = stuckComponent("alias")
			m.mount(root, fixture.comp, {budget: 20, onExitTimeout: function(report) { reports.push(report) }})

			m.mount(root, null)

			return wait(80).then(function() {
				o(reports.length).equals(1)
				o(reports[0].budget).equals(20)
				o(reports[0].count).equals(1)
				o(reports[0].hooks[0].fn).equals(fixture.comp.onbeforeremove)

				fixture.d.resolve()
				return wait(0)
			}).then(function() {
				o(reports.length).equals(1)
			})
		})
	})

	o.spec("budget cycle semantics", function() {
		o("forces the round at expiry, reports the unfinished hook, releases DOM identity and handlers, and ignores the late callback", function() {
			o.timeout(10000)
			var reports = []
			var fixture = stuckComponent("flagship")
			m.mount(root, fixture.comp, {
				exitBudget: 25,
				onExitTimeout: function(report) { reports.push(report) },
				onError: o.spy()
			})
			var oldDom = root.firstChild

			m.mount(root, null)

			// Before the budget elapses the historical delayed-removal state
			// is visible: the old DOM is still connected with its listener.
			o(root.childNodes.length).equals(1)
			o(root.firstChild).equals(oldDom)
			o(fixture.removeSpy.callCount).equals(0)
			o(listenerCount(oldDom)).equals(1)

			return wait(80).then(function() {
				// Uniform forced convergence of this removal round.
				o(root.childNodes.length).equals(0)
				o(oldDom.parentNode).equals(null)
				o(fixture.removeSpy.callCount).equals(1)
				o(listenerCount(oldDom)).equals(0)

				// The report names exactly the hook that never settled.
				o(reports.length).equals(1)
				var report = reports[0]
				o(report.budget).equals(25)
				o(report.reason).equals("budget")
				o(report.timedOut).equals(true)
				o(report.count).equals(1)
				o(report.hooks.length).equals(1)
				var hook = report.hooks[0]
				o(hook.hook).equals("onbeforeremove")
				o(hook.owner).equals("state")
				o(hook.fn).equals(fixture.comp.onbeforeremove)
				o(hook.vnode.tag).equals(fixture.comp)
				o(hook.label.indexOf("onbeforeremove") >= 0).equals(true)

				// The old promise settles only after the budget already closed
				// the cycle: no duplicate onremove, no listener re-add.
				fixture.d.resolve()
				return wait(0)
			}).then(function() {
				o(fixture.removeSpy.callCount).equals(1)
				o(listenerCount(oldDom)).equals(0)
				o(reports.length).equals(1)
				// The released handler is no longer invoked by events on the
				// detached old node.
				oldDom.dispatchEvent(clickEvent($window))
				o(fixture.clickSpy.callCount).equals(0)
			})
		})

		o("waits for every hook that settles in time and cancels the budget timer", function() {
			o.timeout(10000)
			var reports = []
			var fixture = stuckComponent("timely")
			m.mount(root, fixture.comp, {exitBudget: 80, onExitTimeout: function(report) { reports.push(report) }})
			var oldDom = root.firstChild

			m.mount(root, null)

			return wait(15).then(function() {
				o(fixture.removeSpy.callCount).equals(0)
				fixture.d.resolve()
				return wait(0)
			}).then(function() {
				// Normal promise-driven completion still waits for the hook and
				// runs the full removal lifecycle.
				o(root.childNodes.length).equals(0)
				o(oldDom.parentNode).equals(null)
				o(fixture.removeSpy.callCount).equals(1)
				o(reports.length).equals(0)
				// Natural completion keeps the historical listener behaviour
				// (the EventDict is detached from redraw but not force-removed).
				o(listenerCount(oldDom)).equals(1)

				// Wait well past the budget: the cancelled timer must not fire.
				return wait(120)
			}).then(function() {
				o(reports.length).equals(0)
				o(fixture.removeSpy.callCount).equals(1)
			})
		})

		o("reports both state and attrs onbeforeremove hooks of one component", function() {
			o.timeout(10000)
			var reports = []
			var stateRemove = o.spy()
			var attrsRemove = o.spy()
			var d1 = deferred()
			var d2 = deferred()
			var comp = {
				view: function() { return h("div", "double") },
				onbeforeremove: function() { return d1.promise },
				onremove: stateRemove
			}
			var vnode = h(comp, {
				onbeforeremove: function() { return d2.promise },
				onremove: attrsRemove
			})
			render(root, vnode, undefined, {exitBudget: 25, onExitTimeout: function(r) { reports.push(r) }})

			render(root, [], undefined, {exitBudget: 25, onExitTimeout: function(r) { reports.push(r) }})

			return wait(80).then(function() {
				o(reports.length).equals(1)
				o(reports[0].count).equals(2)
				o(reports[0].hooks.map(function(h) { return h.owner })).deepEquals(["state", "attrs"])
				o(reports[0].hooks[0].fn).equals(comp.onbeforeremove)
				o(reports[0].hooks[1].fn).equals(vnode.attrs.onbeforeremove)
				// Both onremove sources fire exactly once despite the shared
				// forced convergence and the later unresolved continuations.
				o(stateRemove.callCount).equals(1)
				o(attrsRemove.callCount).equals(1)

				d1.resolve()
				d2.resolve()
				return wait(0)
			}).then(function() {
				o(stateRemove.callCount).equals(1)
				o(attrsRemove.callCount).equals(1)
				o(reports.length).equals(1)
			})
		})

		o("shares one cycle and budget across components removed in the same render pass", function() {
			o.timeout(10000)
			var reports = []
			var c1 = stuckComponent("shared-1")
			var c2 = stuckComponent("shared-2")
			var v1 = h(c1.comp)
			var v2 = h(c2.comp)
			var options = {exitBudget: 30, onExitTimeout: function(r) { reports.push(r) }}

			render(root, [v1, v2], undefined, options)
			var dom1 = v1.dom
			var dom2 = v2.dom
			o(root.childNodes.length).equals(2)
			o(root.childNodes[0]).equals(dom1)
			o(root.childNodes[1]).equals(dom2)

			// One removal pass removes both: a single shared cycle.
			render(root, [], undefined, options)

			// c1 finishes inside the budget; c2 never settles.
			return wait(10).then(function() {
				c1.d.resolve()
				return wait(0)
			}).then(function() {
				o(c1.removeSpy.callCount).equals(1)
				o(dom1.parentNode).equals(null)
				o(c2.removeSpy.callCount).equals(0)

				return wait(70)
			}).then(function() {
				// Only the still-unfinished c2 hook is reported and forced.
				o(reports.length).equals(1)
				o(reports[0].count).equals(1)
				o(reports[0].hooks[0].fn).equals(c2.comp.onbeforeremove)

				o(c1.removeSpy.callCount).equals(1)
				o(c2.removeSpy.callCount).equals(1)
				o(dom1.parentNode).equals(null)
				o(dom2.parentNode).equals(null)
				o(listenerCount(dom2)).equals(0)

				c2.d.resolve()
				return wait(0)
			}).then(function() {
				o(c2.removeSpy.callCount).equals(1)
				o(reports.length).equals(1)
				o(root.childNodes.length).equals(0)
			})
		})

		o("cleans every node of a multi-root fragment and releases all listeners", function() {
			o.timeout(10000)
			var reports = []
			var clickA = o.spy()
			var clickB = o.spy()
			var d = deferred()
			var fragVnode = fragment(
				{onbeforeremove: function() { return d.promise }},
				h("div", {class: "a", onclick: clickA}, "a"),
				h("div", {class: "b", onclick: clickB}, "b")
			)

			render(root, fragVnode, undefined, {exitBudget: 25, onExitTimeout: function(r) { reports.push(r) }})
			var nodeA = fragVnode.children[0].dom
			var nodeB = fragVnode.children[1].dom
			o(root.childNodes.length).equals(2)
			o(root.childNodes[0]).equals(nodeA)
			o(root.childNodes[1]).equals(nodeB)
			o(listenerCount(nodeA)).equals(1)
			o(listenerCount(nodeB)).equals(1)

			render(root, [], undefined, {exitBudget: 25, onExitTimeout: function(r) { reports.push(r) }})

			return wait(80).then(function() {
				o(root.childNodes.length).equals(0)
				o(nodeA.parentNode).equals(null)
				o(nodeB.parentNode).equals(null)
				o(listenerCount(nodeA)).equals(0)
				o(listenerCount(nodeB)).equals(0)
				o(reports.length).equals(1)
				o(reports[0].count).equals(1)
				o(reports[0].hooks[0].owner).equals("attrs")
				o(reports[0].hooks[0].tag).equals("[")
				o(reports[0].hooks[0].fn).equals(fragVnode.attrs.onbeforeremove)

				nodeA.dispatchEvent(clickEvent($window))
				nodeB.dispatchEvent(clickEvent($window))
				o(clickA.callCount).equals(0)
				o(clickB.callCount).equals(0)

				d.resolve()
				return wait(0)
			}).then(function() {
				o(reports.length).equals(1)
			})
		})
	})

	o.spec("mount root lifecycle", function() {
		o("forces earlier redraw rounds and the root teardown together for parent/child components", function() {
			o.timeout(10000)
			var reports = []
			var onTimeout = function(r) { reports.push(r) }
			var ui = {showChild: true}
			var childFixture = stuckComponent("child")
			var parentRemove = o.spy()
			var parentClick = o.spy()
			var parentD = deferred()
			var Parent = {
				view: function() {
					return h("div", {class: "parent", onclick: parentClick},
						ui.showChild ? h(childFixture.comp) : "empty"
					)
				},
				onbeforeremove: function() { return parentD.promise },
				onremove: parentRemove
			}

			m.mount(root, Parent, {exitBudget: 25, onExitTimeout: onTimeout})
			var parentDom = root.firstChild
			var childDom = parentDom.firstChild
			o(parentDom.nodeName).equals("DIV")
			o(childDom.className).equals("child")
			o(listenerCount(parentDom)).equals(1)
			o(listenerCount(childDom)).equals(1)

			// A redraw removes the child while the parent stays: the child's
			// exit round starts and its promise never settles.
			ui.showChild = false
			m.redraw.sync()
			// The zombie span stays first; the replacement text is appended.
			o(parentDom.firstChild).equals(childDom)
			o(parentDom.childNodes[1].nodeValue).equals("empty")
			o(childDom.parentNode).equals(parentDom) // zombie still in DOM
			o(childFixture.removeSpy.callCount).equals(0)

			// Unmounting the root explicitly force-converges the earlier child
			// round and starts the parent's own budgeted teardown round.
			m.mount(root, null)

			return wait(80).then(function() {
				// Both levels finalized exactly once and all DOM/listener refs
				// are released, regardless of the two pending promises.
				o(root.childNodes.length).equals(0)
				o(parentDom.parentNode).equals(null)
				o(childDom.parentNode).equals(null)
				o(parentRemove.callCount).equals(1)
				o(childFixture.removeSpy.callCount).equals(1)
				o(listenerCount(parentDom)).equals(0)
				o(listenerCount(childDom)).equals(0)

				// One report from the explicit root-unmount force of the child
				// round, one from the parent teardown budget expiry.
				o(reports.length).equals(2)
				var fns = reports.map(function(r) { return r.hooks[0].fn })
				o(fns.indexOf(childFixture.comp.onbeforeremove) >= 0).equals(true)
				o(fns.indexOf(Parent.onbeforeremove) >= 0).equals(true)
				var reasons = reports.map(function(r) { return r.reason }).sort()
				o(reasons).deepEquals(["budget", "root-unmount"])

				parentD.resolve()
				childFixture.d.resolve()
				return wait(0)
			}).then(function() {
				o(parentRemove.callCount).equals(1)
				o(childFixture.removeSpy.callCount).equals(1)
				o(reports.length).equals(2)
			})
		})

		o("keeps two mount roots independent with their own budgets and cycles", function() {
			o.timeout(10000)
			var r1 = newRoot()
			var r2 = newRoot()
			var f1 = stuckComponent("root-one")
			var f2 = stuckComponent("root-two")
			var reports1 = []
			var reports2 = []

			m.mount(r1, f1.comp, {exitBudget: 20, onExitTimeout: function(r) { reports1.push(r) }})
			m.mount(r2, f2.comp, {exitBudget: 260, onExitTimeout: function(r) { reports2.push(r) }})
			var dom1 = r1.firstChild
			var dom2 = r2.firstChild

			m.mount(r1, null)
			m.mount(r2, null)

			// The short budget of root 1 fires long before root 2's budget.
			return wait(80).then(function() {
				o(r1.childNodes.length).equals(0)
				o(dom1.parentNode).equals(null)
				o(f1.removeSpy.callCount).equals(1)
				o(listenerCount(dom1)).equals(0)
				o(reports1.length).equals(1)
				o(reports1[0].hooks[0].fn).equals(f1.comp.onbeforeremove)

				// Root 2 is untouched by root 1's cycle/timer.
				o(r2.childNodes.length).equals(1)
				o(r2.firstChild).equals(dom2)
				o(dom2.parentNode).equals(r2)
				o(f2.removeSpy.callCount).equals(0)
				o(reports2.length).equals(0)
				o(listenerCount(dom2)).equals(1)

				return wait(300)
			}).then(function() {
				o(r2.childNodes.length).equals(0)
				o(dom2.parentNode).equals(null)
				o(f2.removeSpy.callCount).equals(1)
				o(listenerCount(dom2)).equals(0)
				o(reports2.length).equals(1)
				o(reports2[0].hooks[0].fn).equals(f2.comp.onbeforeremove)
				// Root 1's report never mentions root 2's hook.
				o(reports1[0].hooks.length).equals(1)
				o(reports1[0].hooks[0].fn).notEquals(f2.comp.onbeforeremove)

				f1.d.resolve()
				f2.d.resolve()
				return wait(0)
			}).then(function() {
				o(f1.removeSpy.callCount).equals(1)
				o(f2.removeSpy.callCount).equals(1)
			})
		})

		o("does not let a late old callback touch a same-key new component", function() {
			o.timeout(10000)
			var reports = []
			var oldFixture = stuckComponent("same-key-old")
			var newClick = o.spy()
			var newRemove = o.spy()
			var NewComp = {
				view: function() { return h("div", {class: "same-key-new", onclick: newClick}, "new") },
				onremove: newRemove
			}

			var oldVnode = h(oldFixture.comp, {key: "k"})
			render(root, [oldVnode], undefined, {exitBudget: 25, onExitTimeout: function(r) { reports.push(r) }})
			var oldDom = oldVnode.dom

			// Same key, different component: the keyed diff removes the old
			// vnode (its hook hangs) and creates the new one alongside the
			// zombie DOM.
			var newVnode = h(NewComp, {key: "k"})
			render(root, [newVnode], undefined, {exitBudget: 25, onExitTimeout: function(r) { reports.push(r) }})
			var newDom = newVnode.dom

			o(oldDom).notEquals(newDom)
			o(root.childNodes.length).equals(2)
			o(root.childNodes.indexOf(oldDom)).equals(0)
			o(root.childNodes.indexOf(newDom)).equals(1)

			return wait(80).then(function() {
				// Budget force only converges the OLD unit.
				o(reports.length).equals(1)
				o(reports[0].hooks[0].fn).equals(oldFixture.comp.onbeforeremove)
				o(oldFixture.removeSpy.callCount).equals(1)
				o(newRemove.callCount).equals(0)

				// Actual DOM identity is preserved for the new node.
				o(root.childNodes.length).equals(1)
				o(root.firstChild).equals(newDom)
				o(newDom.parentNode).equals(root)
				o(oldDom.parentNode).equals(null)

				// Old listeners are released; the new component's handler is
				// still registered and live.
				o(listenerCount(oldDom)).equals(0)
				o(listenerCount(newDom)).equals(1)

				oldDom.dispatchEvent(clickEvent($window))
				o(oldFixture.clickSpy.callCount).equals(0)
				newDom.dispatchEvent(clickEvent($window))
				o(newClick.callCount).equals(1)

				// The old promise finally settles after the budget expired.
				oldFixture.d.resolve()
				return wait(0)
			}).then(function() {
				o(oldFixture.removeSpy.callCount).equals(1)
				o(newRemove.callCount).equals(0)
				o(root.firstChild).equals(newDom)
				o(root.childNodes.length).equals(1)
				o(listenerCount(newDom)).equals(1)
			})
		})
	})

	o.spec("error reporting", function() {
		o("routes rejected hook promises to onError without unhandled rejections and still removes", function() {
			o.timeout(10000)
			var unhandled = []
			function onUnhandled(error) { unhandled.push(error) }
			if (typeof process !== "undefined" && typeof process.on === "function") {
				process.on("unhandledRejection", onUnhandled)
			}

			var errors = []
			var removeSpy = o.spy()
			var comp = {
				view: function() { return h("div", "rejecting") },
				onbeforeremove: function() { return Promise.reject(new Error("exit hook boom")) },
				onremove: removeSpy
			}
			var oldDom
			render(root, h(comp), undefined, {
				exitBudget: 100,
				onError: function(error, descriptor) { errors.push({error: error, descriptor: descriptor}) },
				onExitTimeout: function() { throw new Error("timeout reporter should not run") }
			})
			oldDom = root.firstChild
			render(root, [], undefined, {
				exitBudget: 100,
				onError: function(error, descriptor) { errors.push({error: error, descriptor: descriptor}) },
				onExitTimeout: function() { throw new Error("timeout reporter should not run") }
			})

			return wait(60).then(function() {
				o(errors.length).equals(1)
				o(errors[0].error instanceof Error).equals(true)
				o(errors[0].error.message).equals("exit hook boom")
				o(errors[0].descriptor.hook).equals("onbeforeremove")
				o(removeSpy.callCount).equals(1)
				o(root.childNodes.length).equals(0)
				o(oldDom.parentNode).equals(null)
				o(unhandled.length).equals(0)
				if (typeof process !== "undefined" && typeof process.removeListener === "function") {
					process.removeListener("unhandledRejection", onUnhandled)
				}
			})
		})
	})
})
