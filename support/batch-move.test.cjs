const test = require('node:test');
const assert = require('node:assert/strict');
const { tree } = require('./tree.cjs');

// jsdom evaluates the tree sources in its own window realm, so arrays/objects
// produced by the instance are not reference-equal to Node literals under
// deepStrictEqual. Clone through JSON for structural assertions (same trick
// as support/baseline.test.cjs).
const plain = value => JSON.parse(JSON.stringify(value));

// ---- test helpers -------------------------------------------------------

// Independent oracle for the zero-based visible pre-order row list used by
// move_nodes_before: no virtual root, no hidden subtree, no collapsed
// descendants.
function visibleRows(t) {
	const m = t._model.data;
	const out = [];
	(function walk(pid) {
		const p = m[pid];
		if (!p) { return; }
		for (const id of p.children) {
			const n = m[id];
			if (!n || n.state.hidden) { continue; }
			out.push(id);
			if (n.state.opened) { walk(id); }
		}
	})('#');
	return out;
}

// Nested id structure of the whole loaded model.
function structure(t) {
	const m = t._model.data;
	const walk = id => (m[id].children || []).map(walk);
	return m['#'].children.map(walk);
}

// Direct child LI ids of the DOM node with the given id, in document order.
function domChildIds(x, id) {
	return plain(x.el.find('#' + id + ' > ul.jstree-children > li.jstree-node').map(function () {
		return this.id;
	}).get());
}

function rootDomIds(x) {
	return plain(x.el.find('> ul.jstree-container-ul > li.jstree-node').map(function () {
		return this.id;
	}).get());
}

const CANONICAL = [
	{ id: 'p', text: 'P', state: { opened: true }, children: [
		{ id: 'a', text: 'A', data: { keep: 'me' } },
		{ id: 'b', text: 'B' } ] },
	{ id: 'q', text: 'Q', state: { opened: true }, children: [
		{ id: 'c', text: 'C' } ] }
];

// ---- cross-parent (the spec's worked example) ---------------------------

test('cross-parent: [b,a] before visible row 4 yields Q=[a,b,c], returns pre-order ids and keeps DOM/selection', async () => {
	const x = await tree(CANONICAL);
	try {
		const t = x.instance;
		assert.equal(typeof t.move_nodes_before, 'function');
		assert.deepEqual(visibleRows(t), ['p', 'a', 'b', 'q', 'c']);

		const aBefore = t.get_node('a');
		const bBefore = t.get_node('b');
		t.select_node('a');
		assert.equal(t.is_selected('a'), true);

		// row 4 is c (visible sequence P,a,b,Q,c); c's real parent is Q
		const ret = t.move_nodes_before(['b', 'a'], 4);

		// input order [b,a] is ignored: top-level sources sort by pre-call pre-order
		assert.deepEqual(plain(ret), ['a', 'b']);
		assert.deepEqual(plain(t.get_node('p').children), []);
		assert.deepEqual(plain(t.get_node('q').children), ['a', 'b', 'c']);

		// original model node objects, ids and data are preserved
		assert.equal(t.get_node('a'), aBefore);
		assert.equal(t.get_node('b'), bBefore);
		assert.equal(t.get_node('a').id, 'a');
		assert.equal(t.get_node('a').data.keep, 'me');
		assert.deepEqual(plain(t.get_node('a').parents), ['q', '#']);
		assert.deepEqual(plain(t.get_node('b').parents), ['q', '#']);

		// selection set and selection marks survive the full DOM redraw
		assert.deepEqual(plain(t.get_selected()), ['a']);
		assert.equal(t.is_selected('a'), true);
		const aAnchor = t.get_node('a', true).children('.jstree-anchor');
		assert.equal(aAnchor.attr('aria-selected'), 'true');
		assert.equal(aAnchor.hasClass('jstree-clicked'), true);

		// real DOM order matches the model, including the emptied P
		assert.deepEqual(domChildIds(x, 'q'), ['a', 'b', 'c']);
		assert.equal(x.el.find('#p > ul.jstree-children').length, 0);
		assert.deepEqual(rootDomIds(x), ['p', 'q']);
		assert.equal(t.get_node('p', true).hasClass('jstree-leaf'), true);

		console.log('batch cross-parent example matches the specification');
	} finally { x.close(); }
});

// ---- same-parent reorder ------------------------------------------------

test('same-parent: block is inserted before the bound sibling and DOM/selection follow', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A' }, { id: 'b', text: 'B' }, { id: 'c', text: 'C' } ] }
	]);
	try {
		const t = x.instance;
		// visible rows: P=0, a=1, b=2, c=3 -> row 2 binds b
		const rowB = visibleRows(t).indexOf('b');
		t.select_node('b');
		const ret = t.move_nodes_before(['c', 'a'], rowB); // reversed input, pre-order G=[a,c]

		assert.deepEqual(plain(ret), ['a', 'c']);
		assert.deepEqual(plain(t.get_node('p').children), ['a', 'c', 'b']);
		assert.deepEqual(domChildIds(x, 'p'), ['a', 'c', 'b']);

		// the anchor b stayed in the same parent and remains selected
		assert.equal(t.is_selected('b'), true);
		assert.equal(t.get_node('b', true).children('.jstree-anchor').hasClass('jstree-clicked'), true);
		assert.equal(t.get_node('b', true).children('.jstree-anchor').attr('aria-selected'), 'true');
		// moved nodes keep their open flags
		assert.equal(t.get_node('a').state.opened, false);
		console.log('batch same-parent reorder and selection marks agree');
	} finally { x.close(); }
});

// ---- ancestor / descendant overlap and identity dedup --------------------

test('ancestor overlap: selecting p and a moves only p with its whole subtree; duplicates dedupe', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A', state: { opened: true }, children: [
				{ id: 'a1', text: 'A1' } ] },
			{ id: 'b', text: 'B' } ] },
		{ id: 'q', text: 'Q', state: { opened: true }, children: [
			{ id: 'c', text: 'C' } ] }
	]);
	try {
		const t = x.instance;
		t.select_node('a1');
		t.select_node('c');
		const a1Before = t.get_node('a1');

		const rowC = visibleRows(t).indexOf('c'); // selection opened a: rows include a1
		const ret = t.move_nodes_before(['a', 'p', 'p'], rowC);

		// p absorbs a; repeated p id is deduped; p's whole subtree (a, a1 and b) travels
		assert.deepEqual(plain(ret), ['p']);
		assert.deepEqual(plain(t.get_node('#').children), ['q']);
		assert.deepEqual(plain(t.get_node('q').children), ['p', 'c']);
		assert.deepEqual(plain(t.get_node('p').children), ['a', 'b']);
		assert.deepEqual(plain(t.get_node('a').children), ['a1']);

		// ancestry chains are rewritten for the moved root and every descendant
		assert.deepEqual(plain(t.get_node('p').parents), ['q', '#']);
		assert.deepEqual(plain(t.get_node('a').parents), ['p', 'q', '#']);
		assert.deepEqual(plain(t.get_node('a1').parents), ['a', 'p', 'q', '#']);
		assert.deepEqual(plain(t.get_node('b').parents), ['p', 'q', '#']);
		assert.equal(t.get_node('a1'), a1Before);

		// complete selection set survives (one node inside the moved subtree, one outside)
		assert.deepEqual(plain(t.get_selected().sort()), ['a1', 'c']);
		assert.equal(t.is_selected('a1'), true);
		assert.equal(t.is_selected('c'), true);
		assert.equal(t.get_node('a1', true).children('.jstree-anchor').attr('aria-selected'), 'true');
		assert.equal(t.get_node('c', true).children('.jstree-anchor').attr('aria-selected'), 'true');

		// DOM nesting of the carried subtree and block position
		assert.deepEqual(domChildIds(x, 'q'), ['p', 'c']);
		assert.deepEqual(domChildIds(x, 'p'), ['a', 'b']);
		assert.deepEqual(domChildIds(x, 'a'), ['a1']);
		assert.equal(t.get_node('p', true).hasClass('jstree-open'), true);
		console.log('batch ancestor overlap carries the subtree and preserves selection');
	} finally { x.close(); }
});

// ---- collapsed row positioning and append-at-end ------------------------

test('collapsed parent row binds the parent itself; collapsed descendants stay unrendered and state is kept', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [ { id: 'a', text: 'A' } ] },
		{ id: 'q', text: 'Q', children: [ { id: 'c', text: 'C' }, { id: 'd', text: 'D' } ] }
	]);
	try {
		const t = x.instance;
		assert.deepEqual(visibleRows(t), ['p', 'a', 'q']); // Q collapsed: c,d not counted
		const rowQ = visibleRows(t).indexOf('q');

		const ret = t.move_nodes_before(['a'], rowQ); // insert before Q at root level
		assert.deepEqual(plain(ret), ['a']);
		assert.deepEqual(plain(t.get_node('#').children), ['p', 'a', 'q']);
		assert.deepEqual(plain(t.get_node('p').children), []);
		assert.deepEqual(plain(t.get_node('q').children), ['c', 'd']);

		// Q stays collapsed and its descendants are still not in the real DOM
		assert.equal(t.get_node('q').state.opened, false);
		assert.equal(t.get_node('q', true).hasClass('jstree-closed'), true);
		assert.equal(t.get_node('q', true).children('.jstree-anchor').attr('aria-expanded'), 'false');
		assert.equal(x.el.find('#c').length, 0);
		assert.equal(x.el.find('#d').length, 0);
		assert.deepEqual(rootDomIds(x), ['p', 'a', 'q']);
		console.log('batch collapsed-row binding preserves collapsed state and DOM scope');
	} finally { x.close(); }
});

test('rowIndex equal to visible row count appends the group to the virtual root end', async () => {
	const x = await tree(CANONICAL);
	try {
		const t = x.instance;
		const count = visibleRows(t).length; // 5
		let events = 0;
		x.el.on('move_node.jstree', () => { events += 1; });

		const ret = t.move_nodes_before(['b', 'a'], count);
		assert.deepEqual(plain(ret), ['a', 'b']);
		assert.deepEqual(plain(t.get_node('#').children), ['p', 'q', 'a', 'b']);
		assert.deepEqual(plain(t.get_node('p').children), []);
		assert.deepEqual(rootDomIds(x), ['p', 'q', 'a', 'b']);
		assert.equal(events, 2);
		console.log('batch append at visible-count targets the virtual root end');
	} finally { x.close(); }
});

// ---- hidden row positioning ---------------------------------------------

test('hidden nodes and their descendants are excluded from row numbering and stay where they were', async () => {
	// Sharp mapping case: hiding b changes the row index of c from 4 to 3 while
	// c is still the first child of Q (children index 0).
	const x = await tree(CANONICAL);
	try {
		const t = x.instance;
		t.hide_node('b');
		assert.deepEqual(visibleRows(t), ['p', 'a', 'q', 'c']);

		const rowC = visibleRows(t).indexOf('c'); // 3
		const ret = t.move_nodes_before(['a'], rowC);
		assert.deepEqual(plain(ret), ['a']);
		assert.deepEqual(plain(t.get_node('q').children), ['a', 'c']);
		assert.deepEqual(plain(t.get_node('p').children), ['b']);
		assert.equal(t.get_node('b').state.hidden, true);
		assert.equal(t.get_node('b', true).hasClass('jstree-hidden'), true);
		assert.deepEqual(domChildIds(x, 'q'), ['a', 'c']);
		assert.deepEqual(domChildIds(x, 'p'), ['b']);
		console.log('batch hidden sibling does not shift row binding or move out of place');
	} finally { x.close(); }

	// A hidden opened parent carries its own (also non-visible) descendant; the
	// visible row before which we insert is b, whose children index inside P is 1.
	const y = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A', state: { hidden: true, opened: true }, children: [ { id: 'a1', text: 'A1' } ] },
			{ id: 'b', text: 'B' } ] },
		{ id: 'q', text: 'Q', state: { opened: true }, children: [ { id: 'c', text: 'C' } ] }
	]);
	try {
		const t = y.instance;
		assert.deepEqual(visibleRows(t), ['p', 'b', 'q', 'c']);
		const rowB = visibleRows(t).indexOf('b'); // 1
		const ret = t.move_nodes_before(['c'], rowB);
		assert.deepEqual(plain(ret), ['c']);
		assert.deepEqual(plain(t.get_node('p').children), ['a', 'c', 'b']);
		assert.deepEqual(plain(t.get_node('q').children), []);
		assert.deepEqual(plain(t.get_node('a').children), ['a1']);
		assert.equal(t.get_node('a', true).hasClass('jstree-hidden'), true);
		assert.equal(y.el.find('#a1').length, 1); // rendered inside the hidden subtree
		assert.deepEqual(domChildIds(y, 'p'), ['a', 'c', 'b']);
		assert.deepEqual(domChildIds(y, 'a'), ['a1']);
		console.log('batch hidden subtree remains intact in model and DOM');
	} finally { y.close(); }
});

// ---- argument / structural rejection -------------------------------------

test('invalid ids, virtual root, bad rowIndex and in-subtree anchors reject the whole group atomically', async () => {
	const x = await tree(CANONICAL);
	try {
		const t = x.instance;
		let events = 0;
		x.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));

		const badCalls = [
			['unknown source', ['zzz'], 4],
			['virtual root source', ['#'], 4],
			['negative row', ['a'], -1],
			['fractional row', ['a'], 1.5],
			['numeric string row', ['a'], '2'],
			['NaN row', ['a'], NaN],
			['row above visible count', ['a'], 6],
			['anchor inside moved subtree', ['p'], visibleRows(t).indexOf('a')],
			['target parent is the moved root', ['p'], visibleRows(t).indexOf('b')]
		];
		for (const [name, ids, ri] of badCalls) {
			const ret = t.move_nodes_before(ids, ri);
			assert.equal(ret, false, name + ' should return false');
			assert.deepEqual(plain(structure(t)), before, name + ' must not change the model');
		}

		// anchor = descendant of a moved top-level node (a1 under a under p)
		const x2 = await tree([
			{ id: 'p', text: 'P', state: { opened: true }, children: [
				{ id: 'a', text: 'A', state: { opened: true }, children: [ { id: 'a1', text: 'A1' } ] } ] },
			{ id: 'q', text: 'Q', state: { opened: true }, children: [ { id: 'c', text: 'C' } ] }
		]);
		try {
			const t2 = x2.instance;
			let ev2 = 0;
			x2.el.on('move_node.jstree', () => { ev2 += 1; });
			const before2 = plain(structure(t2));
			const rowA1 = visibleRows(t2).indexOf('a1'); // 2
			assert.equal(t2.move_nodes_before(['p'], rowA1), false);
			assert.deepEqual(plain(structure(t2)), before2);
			assert.equal(ev2, 0);
		} finally { x2.close(); }

		// empty id list is success [] and emits nothing, even with an odd rowIndex
		assert.deepEqual(plain(t.move_nodes_before([], 0)), []);
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
		console.log('batch structural validation is atomic and event-free');
	} finally { x.close(); }
});

test('move_nodes_before never triggers lazy loading for loaded nodes', async () => {
	const x = await tree(CANONICAL);
	try {
		const t = x.instance;
		let loadCalls = 0;
		const originalLoad = t.load_node;
		t.load_node = function () { loadCalls += 1; return originalLoad.apply(this, arguments); };
		const rowC = visibleRows(t).indexOf('c');
		const ret = t.move_nodes_before(['a'], rowC);
		assert.deepEqual(plain(ret), ['a']);
		assert.equal(loadCalls, 0);
		assert.deepEqual(plain(t.get_node('q').children), ['a', 'c']);
		console.log('batch move performs no lazy load');
	} finally { x.close(); }
});

// ---- unique plugin: combined final-set duplicates -----------------------

test('unique rejects group-internal duplicate names and final sibling clashes without partial commit', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [ { id: 'a', text: 'dup' } ] },
		{ id: 'r', text: 'R', state: { opened: true }, children: [ { id: 'e', text: 'dup' } ] },
		{ id: 'q', text: 'Q', state: { opened: true }, children: [ { id: 'd', text: 'target' } ] }
	]);
	try {
		const t = x.instance;
		let events = 0;
		x.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));
		const rowD = visibleRows(t).indexOf('d'); // 5

		// each node alone would pass the pre-call sibling check; together Q gets two 'dup'
		const ret = t.move_nodes_before(['a', 'e'], rowD);
		assert.equal(ret, false);
		assert.equal(t.last_error().plugin, 'unique');
		assert.equal(t.last_error().id, 'unique_03');
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
		assert.deepEqual(domChildIds(x, 'q'), ['d']);
		console.log('batch unique combined duplicate rejection is atomic');
	} finally { x.close(); }

	// clash with a name already present in the final target sibling set
	const y = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [ { id: 'a', text: 'same' } ] },
		{ id: 'q', text: 'Q', state: { opened: true }, children: [ { id: 'c', text: 'same' } ] }
	]);
	try {
		const t = y.instance;
		let events = 0;
		y.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));
		const rowC = visibleRows(t).indexOf('c');
		assert.equal(t.move_nodes_before(['a'], rowC), false);
		assert.equal(t.last_error().plugin, 'unique');
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
		assert.deepEqual(plain(t.get_node('q').children), ['c']);
	} finally { y.close(); }

	// repeated identical ids dedupe to a single move and do not clash with themselves
	const z = await tree(CANONICAL);
	try {
		const t = z.instance;
		const rowQ = visibleRows(t).indexOf('q'); // 3: insert before Q at root
		const ret = t.move_nodes_before(['a', 'a', 'a'], rowQ);
		assert.deepEqual(plain(ret), ['a']);
		assert.deepEqual(plain(t.get_node('#').children), ['p', 'a', 'q']);
	} finally { z.close(); }
});

// ---- types plugin: combined capacity ------------------------------------

test('types max_children is judged on the final count: two incoming nodes overflow a cap of 2', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A' }, { id: 'b', text: 'B' } ] },
		{ id: 'q', text: 'Q', type: 'box', state: { opened: true }, children: [
			{ id: 'c', text: 'C' } ] }
	], { types: { default: {}, box: { max_children: 2 } } });
	try {
		const t = x.instance;
		let events = 0;
		x.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));
		const rowC = visibleRows(t).indexOf('c'); // 4

		// per-node pre-call checks see Q length 1 with cap 2 and would both pass;
		// the final Q would hold [a,b,c] = 3 children
		const ret = t.move_nodes_before(['a', 'b'], rowC);
		assert.equal(ret, false);
		assert.equal(t.last_error().plugin, 'types');
		assert.equal(t.last_error().id, 'types_01');
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
		assert.deepEqual(plain(t.get_node('q').children), ['c']);
		assert.deepEqual(plain(t.get_node('p').children), ['a', 'b']);
		assert.deepEqual(domChildIds(x, 'q'), ['c']);
		console.log('batch types combined max_children rejection is atomic');
	} finally { x.close(); }

	// same combined overflow at the virtual root via append
	const y = await tree(CANONICAL, { types: { default: {}, '#': { max_children: 3 } } });
	try {
		const t = y.instance;
		let events = 0;
		y.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));
		const ret = t.move_nodes_before(['a', 'b'], visibleRows(t).length); // append -> root gets 4
		assert.equal(ret, false);
		assert.equal(t.last_error().plugin, 'types');
		assert.equal(t.last_error().id, 'types_01');
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
	} finally { y.close(); }
});

// ---- types plugin: final ancestor depth ---------------------------------

test('types max_depth is evaluated against the final chain: subtree height 2 into cap 1 rejects, cap 2 allows', async () => {
	const data = [
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A', state: { opened: true }, children: [ { id: 'a1', text: 'A1' } ] } ] },
		{ id: 'q', text: 'Q', state: { opened: true }, children: [ { id: 'c', text: 'C' } ] }
	];
	const x = await tree(data, { types: { default: { max_depth: 1 } } });
	try {
		const t = x.instance;
		let events = 0;
		x.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));
		const rowC = visibleRows(t).indexOf('c'); // rows P,a,a1,Q,c -> c is row 4

		const ret = t.move_nodes_before(['a'], rowC); // a carries a1: height 2 under Q cap 1
		assert.equal(ret, false);
		assert.equal(t.last_error().plugin, 'types');
		assert.equal(t.last_error().id, 'types_03');
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
		assert.deepEqual(plain(t.get_node('p').children), ['a']);
		console.log('batch types final max_depth rejection is atomic');
	} finally { x.close(); }

	const y = await tree(data, { types: { default: { max_depth: 2 } } });
	try {
		const t = y.instance;
		const rowC = visibleRows(t).indexOf('c');
		const ret = t.move_nodes_before(['a'], rowC);
		assert.deepEqual(plain(ret), ['a']);
		assert.deepEqual(plain(t.get_node('q').children), ['a', 'c']);
		assert.deepEqual(plain(t.get_node('a').parents), ['q', '#']);
		assert.deepEqual(plain(t.get_node('a1').parents), ['a', 'q', '#']);
		assert.deepEqual(domChildIds(y, 'q'), ['a', 'c']);
		assert.deepEqual(domChildIds(y, 'a'), ['a1']);
		console.log('batch types max_depth at exactly the cap succeeds with rewritten chains');
	} finally { y.close(); }
});

// ---- permission callback reads the old tree -----------------------------

test('core.check_callback is called once per top-level node with the pre-call tree and can reject atomically', async () => {
	const calls = [];
	const x = await tree(CANONICAL, {
		core: {
			check_callback: function (op, node, parent, position, more) {
				if (op === 'move_node') {
					calls.push({
						id: node.id,
						position: position,
						batch: !!(more && more.batch),
						thisIsInstance: this === x.instance,
						pChildren: this.get_node('p').children.slice(),
						qChildren: this.get_node('q').children.slice()
					});
				}
				return true;
			}
		}
	});
	try {
		const t = x.instance;
		const ret = t.move_nodes_before(['b', 'a'], 4);
		assert.deepEqual(plain(ret), ['a', 'b']);
		assert.equal(calls.length, 2);
		assert.deepEqual(calls.map(c => c.id), ['a', 'b']); // final source order, not input order
		assert.deepEqual(calls.map(c => c.position), [0, 1]);
		for (const c of calls) {
			assert.equal(c.batch, true);
			assert.equal(c.thisIsInstance, true);
			// while the callback runs the tree is still the call-start state
			assert.deepEqual(plain(c.pChildren), ['a', 'b']);
			assert.deepEqual(plain(c.qChildren), ['c']);
		}
		console.log('batch permission callbacks observe the pre-call tree in source order');
	} finally { x.close(); }

	// A denial for one node aborts the whole group with no commit and no events.
	const denied = [];
	const y = await tree(CANONICAL, {
		core: {
			check_callback: function (op, node) {
				if (op === 'move_node') { denied.push(node.id); }
				return node.id !== 'b';
			}
		}
	});
	try {
		const t = y.instance;
		let events = 0;
		y.el.on('move_node.jstree', () => { events += 1; });
		const before = plain(structure(t));
		const ret = t.move_nodes_before(['a', 'b'], 4);
		assert.equal(ret, false);
		assert.equal(t.last_error().plugin, 'core');
		assert.equal(t.last_error().id, 'core_03');
		assert.deepEqual(denied, ['a', 'b']);
		assert.equal(events, 0);
		assert.deepEqual(plain(structure(t)), before);
		assert.deepEqual(plain(t.get_node('p').children), ['a', 'b']);
		assert.deepEqual(plain(t.get_node('q').children), ['c']);
		console.log('batch check_callback denial rolls back the entire group');
	} finally { y.close(); }
});

// ---- move_node events describe the commit and see the new tree ----------

test('move_node events use post-commit positions and pre-call positions; first listener sees the full new group', async () => {
	const x = await tree(CANONICAL);
	try {
		const t = x.instance;
		const events = [];
		let firstView = null;
		x.el.on('move_node.jstree', function (e, d) {
			events.push(d);
			if (events.length === 1) {
				firstView = {
					qChildren: t.get_node('q').children.slice(),
					qDom: domChildIds(x, 'q')
				};
			}
		});

		const ret = t.move_nodes_before(['b', 'a'], 4);
		assert.deepEqual(plain(ret), ['a', 'b']);
		assert.equal(events.length, 2);
		assert.deepEqual(events.map(d => d.node.id), ['a', 'b']);

		assert.deepEqual(plain(firstView), { qChildren: ['a', 'b', 'c'], qDom: ['a', 'b', 'c'] });

		const [ea, eb] = events;
		assert.equal(ea.node, t.get_node('a'));
		assert.equal(ea.parent, 'q');
		assert.equal(ea.position, 0);
		assert.equal(ea.old_parent, 'p');
		assert.equal(ea.old_position, 0);
		assert.equal(ea.is_multi, false);
		assert.equal(ea.is_foreign, false);
		assert.equal(ea.old_instance, t);
		assert.equal(ea.new_instance, t);

		assert.equal(eb.node, t.get_node('b'));
		assert.equal(eb.parent, 'q');
		assert.equal(eb.position, 1);
		assert.equal(eb.old_parent, 'p');
		assert.equal(eb.old_position, 1);
		console.log('batch move_node event payloads and first-listener view are correct');
	} finally { x.close(); }

	// Same-parent event: position is the post-reorder index, old_position the
	// call-start index in the same parent.
	const y = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A' }, { id: 'b', text: 'B' }, { id: 'c', text: 'C' } ] }
	]);
	try {
		const t = y.instance;
		const events = [];
		let firstView = null;
		y.el.on('move_node.jstree', function (e, d) {
			events.push(d);
			if (events.length === 1) { firstView = t.get_node('p').children.slice(); }
		});
		const rowA = visibleRows(t).indexOf('a'); // 1: insert c before a
		const ret = t.move_nodes_before(['c'], rowA);
		assert.deepEqual(plain(ret), ['c']);
		assert.deepEqual(plain(firstView), ['c', 'a', 'b']);
		assert.equal(events.length, 1);
		const ev = events[0];
		assert.equal(ev.node.id, 'c');
		assert.equal(ev.parent, 'p');
		assert.equal(ev.position, 0);
		assert.equal(ev.old_parent, 'p');
		assert.equal(ev.old_position, 2);
		assert.deepEqual(domChildIds(y, 'p'), ['c', 'a', 'b']);
		console.log('same-parent batch event positions describe reorder correctly');
	} finally { y.close(); }
});

// ---- mixed same-parent and cross-parent sources in one group ------------

test('mixed group: same-parent member reorders together with cross-parent members and keeps correct event fields', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 's', text: 'S' }, { id: 'x', text: 'X' } ] },
		{ id: 'r', text: 'R', state: { opened: true }, children: [ { id: 'c', text: 'C' } ] }
	]);
	try {
		const t = x.instance;
		// visible rows P=0,s=1,x=2,R=3,c=4 -> row 2 binds x inside P
		const rowX = visibleRows(t).indexOf('x');
		const events = [];
		x.el.on('move_node.jstree', (e, d) => { events.push(d); });

		// input order [c,s]; full pre-order ranks s (1) before c (4) -> G=[s,c]
		const ret = t.move_nodes_before(['c', 's'], rowX);
		assert.deepEqual(plain(ret), ['s', 'c']);
		assert.deepEqual(plain(t.get_node('p').children), ['s', 'c', 'x']);
		assert.deepEqual(plain(t.get_node('r').children), []);
		assert.deepEqual(plain(t.get_node('c').parents), ['p', '#']);
		assert.deepEqual(domChildIds(x, 'p'), ['s', 'c', 'x']);
		assert.deepEqual(domChildIds(x, 'r'), []);

		assert.equal(events.length, 2);
		assert.equal(events[0].node.id, 's');
		assert.equal(events[0].parent, 'p');
		assert.equal(events[0].position, 0);
		assert.equal(events[0].old_parent, 'p');
		assert.equal(events[0].old_position, 0);
		assert.equal(events[1].node.id, 'c');
		assert.equal(events[1].parent, 'p');
		assert.equal(events[1].position, 1);
		assert.equal(events[1].old_parent, 'r');
		assert.equal(events[1].old_position, 0);
		console.log('mixed same/cross-parent batch commit and events are correct');
	} finally { x.close(); }
});

// ---- ordering independent of collapsed state ----------------------------

test('top-level sources inside collapsed branches still order by full-tree pre-order', async () => {
	const x = await tree([
		{ id: 'p', text: 'P', state: { opened: true }, children: [
			{ id: 'a', text: 'A' },
			{ id: 'k', text: 'K', children: [ { id: 'k1', text: 'K1' }, { id: 'k2', text: 'K2' } ] },
			{ id: 'b', text: 'B' } ] },
		{ id: 'q', text: 'Q', state: { opened: true }, children: [ { id: 'c', text: 'C' } ] }
	]);
	try {
		const t = x.instance;
		// k is collapsed: visible rows are p,a,k,b,q,c (k1/k2 excluded)
		assert.deepEqual(visibleRows(t), ['p', 'a', 'k', 'b', 'q', 'c']);
		const rowC = visibleRows(t).indexOf('c'); // 5

		// k1 lives inside the collapsed k (full pre-order rank 3), b rank 5;
		// input is [b,k1] but the moved block must be [k1,b]
		const ret = t.move_nodes_before(['b', 'k1'], rowC);
		assert.deepEqual(plain(ret), ['k1', 'b']);

		assert.deepEqual(plain(t.get_node('q').children), ['k1', 'b', 'c']);
		// k stays collapsed and keeps its remaining child k2
		assert.deepEqual(plain(t.get_node('k').children), ['k2']);
		assert.equal(t.get_node('k').state.opened, false);
		assert.deepEqual(plain(t.get_node('k1').parents), ['q', '#']);

		// k1 is now rendered under the open Q; k2 is still not rendered under collapsed k
		assert.deepEqual(domChildIds(x, 'q'), ['k1', 'b', 'c']);
		assert.equal(x.el.find('#k2').length, 0);
		assert.equal(t.get_node('k', true).hasClass('jstree-closed'), true);
		console.log('collapsed-branch source ordering follows full pre-order');
	} finally { x.close(); }
});
