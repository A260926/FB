"use strict"

var Vnode = require("../render/vnode")
var normalizeExitOptions = require("../render/exitBudget")

module.exports = function(render, schedule, console) {
	var subscriptions = []
	var pending = false
	var offset = -1
	// Per-mount-root exit budget policy. The same normalized policy (and its
	// registry of active removal cycles) is reused by every render pass of a
	// root, including the explicit unmount/replace teardown.
	var exitPolicies = new WeakMap()

	function policyFor(root) {
		if (root == null || (typeof root !== "object" && typeof root !== "function")) return null
		return exitPolicies.get(root) || null
	}

	// Explicit forced convergence for removal rounds started by earlier
	// redraws of this root that are still waiting on `onbeforeremove`
	// promises. Used when the root is unmounted or replaced so teardown is
	// never held hostage by a child promise that never settles. Only active
	// when an exit budget was configured; without a policy the historical
	// wait-forever behavior is untouched.
	function forceRootCycles(policy, reason) {
		if (policy == null || !Array.isArray(policy.cycles)) return
		var cycles = policy.cycles.slice()
		for (var i = 0; i < cycles.length; i++) {
			try {
				cycles[i].force(reason)
			} catch (e) {
				console.error(e)
			}
		}
	}

	function sync() {
		for (offset = 0; offset < subscriptions.length; offset += 2) {
			try { render(subscriptions[offset], Vnode(subscriptions[offset + 1]), redraw, policyFor(subscriptions[offset])) }
			catch (e) { console.error(e) }
		}
		offset = -1
	}

	function redraw() {
		if (!pending) {
			pending = true
			schedule(function() {
				pending = false
				sync()
			})
		}
	}

	redraw.sync = sync

	function mount(root, component, options) {
		if (component != null && component.view == null && typeof component !== "function") {
			throw new TypeError("m.mount expects a component, not a vnode.")
		}

		// Omitting `options` keeps the budget previously configured for this
		// root (e.g. the test harness unmounting with `m.mount(root, null)`).
		var previousPolicy = policyFor(root)
		var policy = options === undefined ? previousPolicy : normalizeExitOptions(options, console)

		var index = subscriptions.indexOf(root)
		if (index >= 0) {
			subscriptions.splice(index, 2)
			if (index <= offset) offset -= 2
			// Close out rounds from previous redraws (registered on the policy
			// the root was mounted with) before tearing the root down, then run
			// the teardown render itself under the (possibly new) budget.
			forceRootCycles(previousPolicy, "root-unmount")
			render(root, [], undefined, policy)
		}

		if (component != null) {
			if (root != null && (typeof root === "object" || typeof root === "function")) exitPolicies.set(root, policy)
			subscriptions.push(root, component)
			render(root, Vnode(component), redraw, policy)
		} else if (root != null && (typeof root === "object" || typeof root === "function")) {
			exitPolicies.delete(root)
		}
	}

	return {mount: mount, redraw: redraw}
}
