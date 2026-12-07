import {RULESET, DECLARATION, COMMENT, KEYFRAMES, MEDIA, SUPPORTS, DOCUMENT, LAYER, CONTAINER, SCOPE} from './Enum.js'

/**
 * Conditional at-rules whose bodies follow the same source-order nesting
 * rules as the component rules they are nested in.
 */
var CONDITIONAL_ATRULES = {}
CONDITIONAL_ATRULES[MEDIA] = 1
CONDITIONAL_ATRULES[SUPPORTS] = 1
CONDITIONAL_ATRULES[DOCUMENT] = 1
CONDITIONAL_ATRULES[LAYER] = 1
CONDITIONAL_ATRULES[CONTAINER] = 1
CONDITIONAL_ATRULES[SCOPE] = 1

/**
 * Compare compile-time source coordinates. Node line/column are captured by
 * the tokenizer while the shared scan walks the input in source order, so
 * they give a stable ordering key inside a single compile.
 *
 * @param {object} a
 * @param {object} b
 * @return {number}
 */
function positionCompare (a, b) {
	return (a.line - b.line) || (a.column - b.column)
}

/**
 * A nested style rule inherits the highest specificity of its parent selector
 * list. Wrapping the expanded list in :is() makes the pseudo-class take the
 * specificity of its most specific argument, which reproduces the nesting
 * selector's specificity rule without implementing a full selector parser.
 * Single-selector parent lists already carry their own weight, so they are
 * returned untouched to keep the expanded output canonical.
 *
 * @param {string[]} props expanded selectors of the nested rule
 * @param {string[]?} parentProps expanded selector list of the nearest enclosing source rule
 * @return {string[]}
 */
function inheritParentSpecificity (props, parentProps) {
	if (!parentProps || sizeof(parentProps) < 2)
		return props

	return [':is(' + props.join(',') + ')']
}

/**
 * @param {any[]} value
 * @return {number}
 */
function sizeof (value) {
	return value.length
}

/**
 * Build a standalone expanded ruleset fragment. The fragment only owns its
 * declaration/comment segment; nested rules are emitted as sibling fragments
 * in source order instead of being merged into the same rule.
 *
 * @param {string[]} props
 * @param {object[]} children
 * @param {object} source
 * @return {object}
 */
function fragment (props, children, source) {
	return {
		value: props.join(','),
		root: null,
		parent: null,
		type: RULESET,
		props: props,
		children: children,
		line: source ? source.line : 0,
		column: source ? source.column : 0,
		length: source ? source.length : 0,
		return: '',
		siblings: null
	}
}

/**
 * Find the nearest real (non-wrapper) source rule enclosing a block node.
 * Synthetic wrapper rules only carry bare declarations of an enclosing
 * component inside a conditional at-rule and are skipped while walking.
 *
 * @param {object} node
 * @return {object?}
 */
function nearestRuleAncestor (node) {
	var parent = node.parent

	while (parent) {
		if (parent.type === RULESET && !parent.nestingWrapper)
			return parent

		parent = parent.parent
	}

	return null
}

/**
 * Rewrite the classic flattened AST into the CSS-nesting cascade shape:
 * declaration runs are split into their own rules at every nesting boundary
 * and every fragment is emitted in source order, wrapped by the conditional
 * at-rules that originally contained it.
 *
 * @param {object[]} root the array returned by the classic parser
 * @return {object[]}
 */
export function createCssNestingTree (root) {
	// Index every source block by its immediate input-structure parent so
	// nested blocks can be recovered even though the classic parser stores
	// flattened rule nodes in shared arrays.
	var blocksByParent = new Map()

	;(function collect (nodes) {
		for (var i = 0; i < nodes.length; i++) {
			var node = nodes[i]

			if (!node || typeof node !== 'object')
				continue

			var isBlock = node.type === RULESET || (typeof node.type === 'string' && node.type.charAt(0) === '@')

			if (isBlock && node.parent) {
				var list = blocksByParent.get(node.parent)

				if (!list)
					blocksByParent.set(node.parent, list = [])

				list.push(node)
			}

			if (Array.isArray(node.children))
				collect(node.children)
		}
	})(root)

	/**
	 * Emit the ordered body of a source rule. Direct declaration runs use
	 * the rule's own (specificity-adjusted) selector list.
	 *
	 * @param {object} rule
	 * @return {object[]}
	 */
	function emitRule (rule) {
		var parentRule = nearestRuleAncestor(rule)
		var ownSelectors = inheritParentSpecificity(rule.props, parentRule ? parentRule.props : null)

		return emitBody(rule, ownSelectors)
	}

	/**
	 * Emit a conditional at-rule group, rebuilding its children in source
	 * order. Keyframes and other block at-rules pass through untouched so
	 * percentage frames keep their bare selectors and the prefixer's
	 * keyframes handling keeps working.
	 *
	 * @param {object} atrule
	 * @return {object}
	 */
	function emitAtrule (atrule) {
		if (atrule.type === KEYFRAMES || !CONDITIONAL_ATRULES[atrule.type])
			return atrule

		atrule.children = emitBody(atrule, null)
		return atrule
	}

	/**
	 * Turn a source block body into an ordered list of output nodes.
	 * Consecutive declarations sharing a selector scope form one segment
	 * rule; nested blocks are emitted at their source position.
	 *
	 * @param {object} scope a rule or conditional at-rule node
	 * @param {string[]?} ownSelectors selector list for the scope's own direct declarations
	 * @return {object[]}
	 */
	function emitBody (scope, ownSelectors) {
		var events = []

		if (scope.type === RULESET) {
			// Declarations/comments written directly in the rule body were
			// collected into the rule node's children by the classic parser,
			// regardless of nesting boundaries. The fragment keeps the source
			// rule's length so middleware such as the prefixer recognizes the
			// selector (e.g. ::placeholder) even when a run starts with a
			// comment node.
			for (var i = 0; i < scope.children.length; i++) {
				var child = scope.children[i]

				if (child.type === DECLARATION || child.type === COMMENT)
					events.push({position: child, kind: 'declaration', node: child, selectors: ownSelectors, length: scope.length})
			}
		}
		else {
			// Declarations directly owned by a rule-less at-rule stay as
			// raw children of the at-rule group.
			for (var j = 0; j < scope.children.length; j++) {
				var direct = scope.children[j]

				if (direct.type === DECLARATION || direct.type === COMMENT)
					events.push({position: direct, kind: 'declaration', node: direct, selectors: null, length: scope.length})
				else if (direct.type === RULESET && direct.nestingWrapper) {
					// Synthetic carrier for bare declarations of an enclosing
					// component rule inside this conditional group. The
					// carrier props are the parent list itself and must keep
					// its original matching and weight.
					for (var k = 0; k < direct.children.length; k++) {
						var wrapped = direct.children[k]

						if (wrapped.type === DECLARATION || wrapped.type === COMMENT)
							events.push({position: wrapped, kind: 'declaration', node: wrapped, selectors: direct.props, length: direct.length})
					}
				}
			}
		}

		// Nested source blocks (real rules and at-rules). Synthetic wrapper
		// rules are carriers, not source blocks.
		var nested = blocksByParent.get(scope) || []

		for (var m = 0; m < nested.length; m++) {
			var block = nested[m]

			if (block.type === RULESET && block.nestingWrapper)
				continue

			events.push({position: block, kind: 'block', node: block})
		}

		events.sort(function (a, b) { return positionCompare(a.position, b.position) })

		var items = []
		var runSelectors = null
		var runNodes = []
		var runSource = null
		var runLength = 0

		/**
		 * Emit the current declaration run as one segment fragment.
		 */
		function flushRun () {
			if (runNodes.length)
				items.push(fragment(runSelectors, runNodes, {
					line: runSource ? runSource.line : 0,
					column: runSource ? runSource.column : 0,
					length: runLength
				}))

			runSelectors = null
			runNodes = []
			runSource = null
			runLength = 0
		}

		for (var e = 0; e < events.length; e++) {
			var event = events[e]

			if (event.kind === 'declaration') {
				if (event.selectors === null) {
					// Raw declaration/comment inside a rule-less at-rule.
					flushRun()
					items.push(event.node)
				}
				else {
					if (runSelectors !== event.selectors)
						flushRun()

					if (!runNodes.length) {
						runSource = event.node
						runLength = event.length || 0
					}

					runSelectors = event.selectors
					runNodes.push(event.node)
				}
			}
			else {
				flushRun()

				var blockNode = event.node

				if (blockNode.type === KEYFRAMES || (typeof blockNode.type === 'string' && blockNode.type.charAt(0) === '@' && !CONDITIONAL_ATRULES[blockNode.type]))
					items.push(blockNode)
				else if (blockNode.type === RULESET) {
					var fragments = emitRule(blockNode)

					for (var f = 0; f < fragments.length; f++)
						items.push(fragments[f])
				}
				else
					items.push(emitAtrule(blockNode))
			}
		}

		flushRun()
		return items
	}

	var output = []

	for (var r = 0; r < root.length; r++) {
		var top = root[r]

		// The classic parser flattens nested blocks into the root array while
		// keeping their input parent link; those are reached through the
		// parent index above. Only genuine roots are dispatched here.
		if (top && top.parent)
			continue

		if (top.type === RULESET && !top.nestingWrapper) {
			var topFragments = emitRule(top)

			for (var t = 0; t < topFragments.length; t++)
				output.push(topFragments[t])
		}
		else if (typeof top.type === 'string' && top.type.charAt(0) === '@')
			output.push(emitAtrule(top))
		else
			output.push(top)
	}

	linkTree(output, null, null)
	return output
}

/**
 * Re-link root/parent/siblings to the rewritten tree so the existing
 * middleware (rulesheet root checks, prefixer lift/copy) traverses the new
 * shape exactly like the classic AST.
 *
 * @param {object[]} nodes
 * @param {object?} parent
 * @param {object?} root
 */
function linkTree (nodes, parent, root) {
	for (var i = 0; i < nodes.length; i++) {
		var node = nodes[i]

		if (!node || typeof node !== 'object')
			continue

		node.siblings = nodes
		node.parent = parent
		node.root = root

		if (node.type === RULESET && Array.isArray(node.children)) {
			for (var j = 0; j < node.children.length; j++) {
				var declaration = node.children[j]

				if (declaration && typeof declaration === 'object') {
					declaration.siblings = node.children
					declaration.parent = node
					declaration.root = node
				}
			}
		}
		else if (Array.isArray(node.children)) {
			linkTree(node.children, node, node)
		}
	}
}
