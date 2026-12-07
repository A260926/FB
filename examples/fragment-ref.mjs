// Runnable demo for Fragment refs: a toolbar made of adjacent DOM roots,
// observed through a FragmentHandle without any wrapper element.
// Run with: node --loader ./support/loader.mjs examples/fragment-ref.mjs
import { h, Fragment, render, createRef } from 'preact';
import { act } from 'preact/test-utils';
import { createDOM } from '../support/dom.mjs';

const { document, app, Event } = createDOM();

const handleRef = createRef();
let clicks = 0;

// The toolbar is several sibling roots: elements and a text node, with no
// enclosing element. `null` contributes nothing.
function toolbar(ids) {
	return h(
		Fragment,
		{ ref: handleRef },
		...ids.map(id => h('button', { id, key: id }, id)),
		'end',
		null
	);
}

const snapshot = label => {
	const nodes = handleRef.current.getDOMNodes();
	console.log(
		`${label}: ${nodes
			.map(node => (node.nodeType === 3 ? `#text("${node.data}")` : node.id))
			.join(', ')}`
	);
	return nodes;
};

act(() => render(toolbar(['new', 'open', 'save']), app));
const handle = handleRef.current;
console.log(`host has no wrapper: ${app.childNodes.length} direct child nodes`);

// One group listener covers every current root, including the text node's
// element siblings; roots added later inherit it automatically.
handle.addEventListener('click', () => clicks++);
snapshot('initial');

const first = snapshot('held snapshot before edits');
// Hold a node that is about to leave the group, the way external code might.
const removedNode = document.querySelector('#open');

// Reorder, drop a root and add one: keyed buttons are reused in place.
act(() => render(toolbar(['save', 'new', 'print']), app));
snapshot('reordered and resized');
console.log(`the earlier snapshot still has ${first.length} nodes`);
console.log(`handle identity is unchanged: ${handleRef.current === handle}`);

// Native bubbling events, dispatched on the real LinkeDOM nodes.
for (const id of ['save', 'new', 'print']) {
	document.querySelector(`#${id}`).dispatchEvent(new Event('click', { bubbles: true }));
}
console.log(`three root clicks -> group count ${clicks}`);

// A removed root keeps no binding even if something still holds the node.
act(() => render(toolbar(['save', 'print']), app));
snapshot('shrunk again');
removedNode.dispatchEvent(new Event('click', { bubbles: true }));
console.log(`click on the removed root is ignored -> count stays ${clicks}`);

// Unmount: the object ref clears and the old handle reports an empty group.
act(() => render(null, app));
console.log(`ref cleared on unmount: ${handleRef.current === null}`);
console.log(`old handle now reports ${handle.getDOMNodes().length} nodes`);
console.log(`host is empty: ${app.childNodes.length === 0}`);
