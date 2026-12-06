"use strict"

// Normalizes the optional exit-budget configuration accepted by `m.mount`
// (and by the renderer's fourth argument).
//
// A budget bounds how long a removal round may wait for `onbeforeremove`
// promises. When no positive budget is configured, `null` is returned and the
// renderer keeps the historical behavior of waiting for every hook to settle.
//
// The normalized policy is shared by every render pass of a mount root (it is
// stored in a WeakMap by `api/mount-redraw`), so the cycles created by each
// removal round can register themselves on `policy.cycles` and be forced
// together when the root is unmounted or replaced.
function normalizeExitOptions(input, logger) {
	if (input == null) return null
	// Already normalized by a previous call (e.g. the mount layer reusing a
	// stored policy).
	if (input.isExitPolicy === true) return input

	var budget
	if (typeof input === "number") {
		budget = input
	} else if (typeof input === "object") {
		budget = firstFiniteNumber(
			input.exitBudget,
			input.exitBudgetMs,
			input.budget,
			input.budgetMs,
			input.removalBudget,
			input.exitTimeout,
			input.timeout
		)
	} else {
		return null
	}

	if (typeof budget !== "number" || !isFinite(budget) || budget < 0) return null

	var onTimeout = firstFunction(
		input.onExitTimeout,
		input.onExitBudgetTimeout,
		input.onExitBudget,
		input.onExitCycleTimeout,
		input.onBudgetTimeout,
		input.onExit,
		input.onTimeout
	)
	var onError = firstFunction(
		input.onError,
		input.onRemovalError,
		input.onHookError,
		input.onExitError
	)

	return {
		isExitPolicy: true,
		budget: budget,
		onTimeout: onTimeout,
		onError: onError,
		logger: logger || (typeof console !== "undefined" ? console : null),
		// Active removal cycles (objects with a `force(reason)` method) for the
		// mount root this policy belongs to.
		cycles: []
	}
}

function firstFiniteNumber() {
	for (var i = 0; i < arguments.length; i++) {
		var value = arguments[i]
		if (typeof value === "number" && isFinite(value) && value >= 0) return value
	}
	return undefined
}

function firstFunction() {
	for (var i = 0; i < arguments.length; i++) {
		if (typeof arguments[i] === "function") return arguments[i]
	}
	return null
}

module.exports = normalizeExitOptions
