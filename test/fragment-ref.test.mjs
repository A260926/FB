import test from 'node:test';
import assert from 'node:assert/strict';
import {
	h,
	Fragment,
	render,
	createRef,
	createPortal,
	Component
} from 'preact';
import { useState, useLayoutEffect } from 'preact/hooks';
import { act } from 'preact/test-utils';
import { createDOM } from '../support/dom.mjs';

const ids = nodes => nodes.map(n => n.id || (n.nodeType === 3 ? `text:${n.data}` : n.nodeName));

test('ref Fragment exposes multiple roots without a wrapper node', () => {
	const { document, app } = createDOM();
	const ref = createRef();
	act(() =>
		render(
			h(
				Fragment,
				{ ref },
				h('button', { id: 'b' }, 'b'),
				'label',
				null,
				false,
				h('span', { id: 's' }, 's')
			),
			app
		)
	);

	const handle = ref.current;
	assert.ok(handle, 'object ref receives a handle');
	const nodes = handle.getDOMNodes();
	assert.deepEqual(ids(nodes), ['b', 'text:label', 's']);
	assert.equal(nodes[0], document.querySelector('#b'));
	assert.equal(nodes[2], document.querySelector('#s'));
	// No extra wrapper was inserted and the roots are direct host children.
	assert.equal(app.childNodes.length, 3);
	assert.equal(app.firstChild, nodes[0]);

	// Every call returns a fresh array, ordered by the current render.
	assert.notEqual(handle.getDOMNodes(), handle.getDOMNodes());
	assert.deepEqual(handle.getDOMNodes(), nodes);

	// A held array stays a snapshot after the group changes.
	const snapshot = handle.getDOMNodes();
	act(() =>
		render(
			h(Fragment, { ref }, h('span', { id: 's' }, 's'), h('i', { id: 'i' })),
			app
		)
	);
	assert.equal(snapshot.length, 3);
	assert.deepEqual(ids(handle.getDOMNodes()), ['s', 'i']);
	assert.equal(ref.current, handle, 'handle identity survives re-renders');

	act(() => render(null, app));
	assert.equal(ref.current, null);
	assert.deepEqual(handle.getDOMNodes(), []);
});

test('keyless ref Fragment returned directly from a function component keeps the ref', () => {
	const { app } = createDOM();
	let attached = 0;
	let detached = 0;
	let cleanups = 0;
	let seen;
	const refCb = handle => {
		if (handle === null) {
			detached++;
			return;
		}
		attached++;
		seen = handle;
		return () => cleanups++;
	};
	function Toolbar() {
		return h(
			Fragment,
			{ ref: refCb },
			h('a', { id: 'a' }),
			h('b', { id: 'bb' })
		);
	}

	act(() => render(h(Toolbar), app));
	assert.equal(attached, 1);
	assert.deepEqual(ids(seen.getDOMNodes()), ['a', 'bb']);
	assert.equal(app.childNodes.length, 2);

	// Parent re-renders while the Fragment persists: the ref is not re-triggered.
	act(() => render(h(Toolbar), app));
	assert.equal(attached, 1);
	assert.equal(detached, 0);
	assert.equal(cleanups, 0);

	act(() => render(null, app));
	assert.equal(cleanups, 1, 'returned cleanup runs on unmount');
	assert.equal(detached, 0);
	assert.deepEqual(seen.getDOMNodes(), []);
});

test('callback ref without a returned cleanup receives null on unmount', () => {
	const { app } = createDOM();
	let handle;
	let nullCalls = 0;
	act(() =>
		render(
			h(
				Fragment,
				{
					ref: value => {
						if (value === null) nullCalls++;
						else handle = value;
					}
				},
				h('div', { id: 'd' })
			),
			app
		)
	);
	assert.ok(handle);
	act(() => render(null, app));
	assert.equal(nullCalls, 1);
	assert.deepEqual(handle.getDOMNodes(), []);
});

test('descendant-only setState updates membership without re-running the parent', () => {
	const { app } = createDOM();
	const ref = createRef();
	let update;
	let parentRenders = 0;
	const layoutCounts = [];
	function Child() {
		const [count, set] = useState(0);
		update = set;
		useLayoutEffect(() => {
			layoutCounts.push(ref.current.getDOMNodes().length);
	 });
		return Array.from({ length: count }, (_, i) =>
			h('em', { key: i }, String(i))
		);
	}
	function Parent() {
		parentRenders++;
		return h(Fragment, { ref }, h(Child));
	}

	act(() => render(h(Parent), app));
	const handle = ref.current;
	assert.deepEqual(handle.getDOMNodes(), []);
	assert.equal(app.childNodes.length, 0);

	act(() => update(1));
	assert.equal(handle.getDOMNodes().length, 1);
	assert.equal(app.childNodes.length, 1);
	assert.equal(parentRenders, 1);
	assert.equal(layoutCounts.at(-1), 1, 'layout effect reads the committed set');

	act(() => update(3));
	assert.equal(handle.getDOMNodes().length, 3);
	assert.ok(handle.getDOMNodes().every(n => n.nodeName === 'EM'));
	assert.equal(app.childNodes.length, 3);
	assert.equal(parentRenders, 1);
	assert.equal(layoutCounts.at(-1), 3);

	act(() => update(0));
	assert.deepEqual(handle.getDOMNodes(), []);
	assert.equal(app.childNodes.length, 0);
	assert.equal(layoutCounts.at(-1), 0);

	act(() => render(null, app));
	assert.equal(ref.current, null);
});

test('ref callback observes the committed members at attach time', () => {
	const { app } = createDOM();
	let handle;
	let observed;
	act(() =>
		render(
			h(
				Fragment,
				{
					ref: value => {
						if (value) {
							handle = value;
							observed = value.getDOMNodes().length;
						}
					}
				},
				h('button'),
				h('button'),
				h('button')
			),
			app
		)
	);
	assert.equal(observed, 3);
	act(() => render(null, app));
	assert.deepEqual(handle.getDOMNodes(), []);
});

test('keyed Fragments keep stable handles and hand listeners over on reorder', () => {
	const { document, app, Event } = createDOM();
	const refA = createRef();
	const refB = createRef();
	const group = (key, ref) =>
		h(
			Fragment,
			{ key, ref },
			h('button', { id: `${key}1` }),
			h('span', { id: `${key}2` })
		);

	act(() => render(h('section', null, group('a', refA), group('b', refB)), app));
	const handleA = refA.current;
	const handleB = refB.current;
	assert.notEqual(handleA, handleB);
	assert.deepEqual(ids(handleA.getDOMNodes()), ['a1', 'a2']);

	let clicksA = 0;
	let clicksB = 0;
	handleA.addEventListener('click', () => clicksA++);
	handleB.addEventListener('click', () => clicksB++);

	const a1 = document.querySelector('#a1');
	const b1 = document.querySelector('#b1');
	act(() =>
		render(h('section', null, group('b', refB), group('a', refA)), app)
	);

	assert.equal(refA.current, handleA, 'keyed reorder keeps the handle');
	assert.equal(refB.current, handleB);
	assert.equal(document.querySelector('#a1'), a1, 'DOM nodes are reused');
	assert.equal(document.querySelector('#b1'), b1);
	assert.deepEqual(
		[...app.firstChild.children].map(n => n.id),
		['b1', 'b2', 'a1', 'a2']
	);

	a1.dispatchEvent(new Event('click', { bubbles: true }));
	b1.dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(clicksA, 1, 'surviving roots stay bound exactly once');
	assert.equal(clicksB, 1);

	act(() => render(null, app));
	assert.deepEqual(handleA.getDOMNodes(), []);
	assert.deepEqual(handleB.getDOMNodes(), []);
	a1.dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(clicksA, 1, 'detached nodes cannot trigger the disposed group');
});

test('nested Fragment groups flatten children and keep independent listeners', () => {
	const { document, app, Event } = createDOM();
	const outer = createRef();
	const inner = createRef();
	let count = 0;
	const shared = () => count++;

	act(() =>
		render(
			h(
				Fragment,
				{ ref: outer },
				h('p', { id: 'p' }),
				h(
					Fragment,
					{ ref: inner },
					h('button', { id: 'btn' }),
					h('span', { id: 'sp' })
				)
			),
			app
		)
	);

	assert.deepEqual(ids(outer.current.getDOMNodes()), ['p', 'btn', 'sp']);
	assert.deepEqual(ids(inner.current.getDOMNodes()), ['btn', 'sp']);

	// The same listener function registered on both groups is one binding per
	// group, so a click on a shared root fires it twice.
	outer.current.addEventListener('click', shared);
	inner.current.addEventListener('click', shared);
	document.querySelector('#btn').dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(count, 2);

	// Removing one group's registration must not touch the other group.
	inner.current.removeEventListener('click', shared);
	inner.current.removeEventListener('click', shared); // removing again is a no-op
	document.querySelector('#btn').dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(count, 3);

	document.querySelector('#p').dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(count, 4, 'outer-only root still fires the outer group');

	act(() => render(null, app));
	document.querySelector('#btn')?.dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(count, 4);
});

test('function components and class components inside a group are flattened to real DOM', () => {
	const { app } = createDOM();
	const ref = createRef();
	function Fn() {
		return [h('i', { key: 'i', id: 'fn-i' }), h('b', { key: 'b', id: 'fn-b' })];
	}
	class Cla extends Component {
		render() {
			return h('em', { id: 'class-em' });
		}
	}
	act(() =>
		render(
			h(Fragment, { ref }, h(Fn), h(Cla), h('u', { id: 'u' })),
			app
		)
	);
	assert.deepEqual(ids(ref.current.getDOMNodes()), [
		'fn-i',
		'fn-b',
		'class-em',
		'u'
	]);
	assert.equal(app.childNodes.length, 4);
	act(() => render(null, app));
});

test('portal content and manually inserted neighbors stay out of the group', () => {
	const { document, app, remote } = createDOM();
	const ref = createRef();
	function Deep() {
		return [
			h('a', { key: 'a', id: 'deep-a' }),
			createPortal(h('b', { id: 'deep-far' }), remote)
		];
	}
	act(() =>
		render(
			h(
				Fragment,
				{ ref },
				h('button', { id: 'local' }),
				createPortal(h('b', { id: 'far' }), remote),
				h(Deep),
				h('span', { id: 'tail' })
			),
			app
		)
	);
	const handle = ref.current;

	assert.deepEqual(ids(handle.getDOMNodes()), ['local', 'deep-a', 'tail']);
	assert.equal(remote.childNodes.length, 2);
	assert.ok([...remote.children].every(n => n.id === 'far' || n.id === 'deep-far'));

	const manual = document.createElement('div');
	manual.id = 'manual';
	app.appendChild(manual);
	assert.ok(
		handle.getDOMNodes().every(n => n.id !== 'manual'),
		'host neighbors owned by someone else are not members'
	);

	act(() => render(null, app));
	assert.equal(remote.childNodes.length, 0, 'portal content is removed with the tree');
	assert.deepEqual(handle.getDOMNodes(), []);
});

test('group events use the native event object and de-duplicate registrations', () => {
	const { app, Event } = createDOM();
	const ref = createRef();
	let target;
	let currentTarget;
	let seenEvent;
	act(() => render(h(Fragment, { ref }, h('button', { id: 'x' })), app));

	const handle = ref.current;
	let calls = 0;
	const listener = event => {
		calls++;
		seenEvent = event;
		target = event.target;
		currentTarget = event.currentTarget;
	};
	handle.addEventListener('click', listener);
	handle.addEventListener('click', listener);
	handle.addEventListener('click', listener);

	const button = app.querySelector('#x');
	const event = new Event('click', { bubbles: true, cancelable: true });
	button.dispatchEvent(event);

	assert.equal(calls, 1, 'identical type/listener is only bound once');
	assert.equal(seenEvent, event, 'the original native event is passed through');
	assert.equal(target, button);
	assert.equal(currentTarget, button);

	handle.removeEventListener('click', listener);
	button.dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(calls, 1);

	act(() => render(null, app));
});

test('added and removed roots hand group listeners over without rebinding survivors', () => {
	const { document, app, Event } = createDOM();
	const ref = createRef();
	let calls = 0;
	act(() =>
		render(
			h(
				Fragment,
				{ ref },
				h('button', { id: 'keep' }),
				h('button', { id: 'gone' })
			),
			app
		)
	);
	const handle = ref.current;
	handle.addEventListener('click', () => calls++);
	const goneNode = document.querySelector('#gone');

	act(() => render(h(Fragment, { ref }, h('button', { id: 'keep' })), app));
	assert.deepEqual(ids(handle.getDOMNodes()), ['keep']);
	goneNode.dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(calls, 0, 'a root that left the group keeps no listener');
	document.querySelector('#keep').dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(calls, 1, 'a surviving root was not re-bound or lost');

	act(() =>
		render(
			h(
				Fragment,
				{ ref },
				h('button', { id: 'keep' }),
				h('button', { id: 'added' })
			),
			app
		)
	);
	document.querySelector('#added').dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(calls, 2, 'a newly added root immediately carries the listeners');

	act(() => render(null, app));
});

test('a listener registered while the group is empty binds roots appearing later', () => {
	const { document, app, Event } = createDOM();
	const ref = createRef();
	let update;
	function Child() {
		const [count, set] = useState(0);
		update = set;
		return Array.from({ length: count }, (_, i) =>
			h('button', { key: i, id: `late-${i}` })
		);
	}
	act(() => render(h(Fragment, { ref }, h(Child)), app));
	const handle = ref.current;
	assert.deepEqual(handle.getDOMNodes(), []);

	let calls = 0;
	handle.addEventListener('click', () => calls++);
	act(() => update(2));
	assert.equal(handle.getDOMNodes().length, 2);
	document.querySelector('#late-0').dispatchEvent(new Event('click', { bubbles: true }));
	document.querySelector('#late-1').dispatchEvent(new Event('click', { bubbles: true }));
	assert.equal(calls, 2);

	act(() => render(null, app));
});

test('replacing the ref detaches the old one and gives the new ref the same handle', () => {
	const { app } = createDOM();
	const objectRef = createRef();
	let cleanups = 0;
	const callbackRef = handle => {
		objectRef.current = handle;
		return () => cleanups++;
	};

	act(() => render(h(Fragment, { ref: callbackRef }, h('div', { id: 'd' })), app));
	const handle = objectRef.current;
	assert.ok(handle);

	const nextRef = createRef();
	act(() =>
		render(
			h(
				Fragment,
				{ ref: nextRef },
				h('div', { id: 'd' }),
				h('div', { id: 'e' })
			),
			app
		)
	);
	assert.equal(cleanups, 1, 'the old callback ref runs its cleanup');
	assert.equal(nextRef.current, handle, 'the replacement ref receives the same handle');
	assert.deepEqual(ids(handle.getDOMNodes()), ['d', 'e']);

	act(() => render(null, app));
	assert.equal(nextRef.current, null);
});

test('unmount clears object refs and silences listeners held by outside code', () => {
	const { document, app, Event } = createDOM();
	const ref = createRef();
	act(() =>
		render(
			h(
				Fragment,
				{ ref },
				h('button', { id: 'one' }),
				h('button', { id: 'two' })
			),
			app
		)
	);
	const handle = ref.current;
	let calls = 0;
	handle.addEventListener('click', () => calls++);
	const held = handle.getDOMNodes();

	act(() => render(null, app));
	assert.equal(ref.current, null);
	assert.deepEqual(handle.getDOMNodes(), []);
	for (const node of held) {
		node.dispatchEvent(new Event('click', { bubbles: true }));
	}
	assert.equal(calls, 0, 'nodes retained externally no longer fire the unmounted group');
});

test('existing elements, class components and plain keyed Fragments keep working', () => {
	const { app } = createDOM();
	const elementRef = createRef();
	let mounted = 0;
	let unmounted = 0;
	class Widget extends Component {
		componentDidMount() {
			mounted++;
		}
		componentWillUnmount() {
			unmounted++;
		}
		render() {
			return h('section', { id: 'widget' }, this.props.children);
		}
	}
	act(() =>
		render(
			h(
				'div',
				{ id: 'host' },
				h('input', { ref: elementRef, id: 'input' }),
				h(Widget, null, h(Fragment, { key: 'plain' }, h('b'), h('i')))
			),
			app
		)
	);
	assert.equal(elementRef.current, app.querySelector('#input'));
	assert.equal(mounted, 1);
	assert.deepEqual(
		[...app.querySelector('#widget').children].map(n => n.nodeName),
		['B', 'I']
	);

	// Refs on ordinary function components remain unsupported (upstream rule:
	// createElement only keeps refs on host nodes and, now, on Fragments).
	function Fn() {
		return h('p');
	}
	assert.equal(h(Fn, { ref: createRef() }).ref == null, true);

	act(() => render(null, app));
	assert.equal(elementRef.current, null);
	assert.equal(unmounted, 1);
});
