import {init, h, toVNode, propsModule, attributesModule, eventListenersModule} from '../build/index.js';

const HTML_NS = 'http://www.w3.org/1999/xhtml';
const SVG_NS = 'http://www.w3.org/2000/svg';
const MATHML_NS = 'http://www.w3.org/1998/Math/MathML';

function check(condition, message) { if (!condition) throw Error(message); }
function fire(elm) {
  const event = document.createEvent('Event');
  event.initEvent('click', true, true);
  elm.dispatchEvent(event);
}
function childNS(vnode) { return vnode.elm.namespaceURI; }

export function run() {
  const lines = [];
  const patch = init([propsModule, attributesModule, eventListenersModule]);

  // --- 1. First creation: MathML core, annotation-xml integration, HTML/SVG
  //         re-entry and explicit data.ns priority.
  const creationMount = document.createElement('div');
  document.body.appendChild(creationMount);
  const creation = patch(creationMount, h('math', [
    h('mrow', [h('mi', 'x'), h('mo', '+'), h('mn', '1')]),
    h('annotation-xml', {attrs: {encoding: 'text/html'}}, [
      h('span', [
        h('svg', {attrs: {viewBox: '0 0 10 10'}}, [h('circle', {attrs: {r: 4}})]),
        h('math', [h('mi', 'nested')])
      ])
    ]),
    h('annotation-xml', {attrs: {encoding: 'application/xhtml+xml'}}, [
      h('div', 'xhtml')
    ]),
    h('annotation-xml', {attrs: {encoding: 'application/x-tex'}}, [
      h('mi', 'tex')
    ]),
    h('annotation-xml', [h('mi', 'no-encoding')]),
    h('annotation-xml', {attrs: {encoding: 'TEXT/HTML'}}, [h('em', 'case')])
  ]));
  check(childNS(creation) === MATHML_NS, 'math root namespace');
  check(creation.children[0].children.every(v => childNS(v) === MATHML_NS),
    'ordinary math descendants');
  const annotations = creation.children.slice(1);
  check(annotations.every(v => childNS(v) === MATHML_NS), 'annotation-xml stays MathML');
  check(annotations[0].children[0].elm.namespaceURI === HTML_NS,
    'annotation-xml text/html children return to HTML');
  check(annotations[0].children[0].children[0].elm.namespaceURI === SVG_NS,
    'HTML subtree re-enters SVG');
  check(annotations[0].children[0].children[1].elm.namespaceURI === MATHML_NS,
    'HTML subtree re-enters MathML');
  check(annotations[0].children[0].children[0].children[0].elm.namespaceURI === SVG_NS,
    'SVG descendants');
  check(annotations[1].children[0].elm.namespaceURI === HTML_NS,
    'application/xhtml+xml children are HTML');
  check(annotations[2].children[0].elm.namespaceURI === MATHML_NS,
    'other encoding keeps MathML');
  check(annotations[3].children[0].elm.namespaceURI === MATHML_NS,
    'missing encoding keeps MathML');
  check(annotations[4].children[0].elm.namespaceURI === HTML_NS,
    'TEXT/HTML uppercase is HTML');

  const svgTree = patch(document.createElement('div'), h('div', [
    h('svg', {attrs: {viewBox: '0 0 10 10'}}, [
      h('linearGradient', [h('stop')]),
      h('foreignObject', [h('div', [h('math', [h('mi', 'inner')])])])
    ])
  ]));
  check(childNS(svgTree.children[0]) === SVG_NS, 'plain svg root');
  check(svgTree.children[0].children[0].elm.localName === 'linearGradient',
    'SVG case-sensitive name is kept');
  check(svgTree.children[0].children[1].elm.firstChild.namespaceURI === HTML_NS,
    'foreignObject children are HTML');
  check(svgTree.children[0].children[1].elm.firstChild.firstChild.namespaceURI === MATHML_NS,
    'math inside foreignObject HTML');

  const explicitSvg = patch(document.createElement('div'),
    h('div', {ns: SVG_NS}, [h('span', [h('leaf')])]));
  check(explicitSvg.elm.namespaceURI === SVG_NS, 'explicit data.ns wins for node');
  check(explicitSvg.elm.firstChild.namespaceURI === SVG_NS,
    'explicit data.ns context is inherited');
  const explicitHtml = patch(document.createElement('div'),
    h('div', {ns: HTML_NS}, [h('svg', [h('circle')])]));
  check(explicitHtml.elm.namespaceURI === HTML_NS, 'explicit HTML namespace');
  check(explicitHtml.elm.firstChild.namespaceURI === SVG_NS,
    'explicit HTML node can still start SVG child');
  lines.push('FIRST_CREATION_OK math-root=MATHML annotations=switch html-svg-math=reenter explicit-ns=honored');

  // --- 2. Encoding round trips and identity across a namespace change.
  let hits = 0;
  const life = {};
  function term(key, label) {
    life[key] ??= {create: 0, insert: 0, destroy: 0, remove: 0};
    return h('a', {key, attrs: {'data-term': key}, on: {click: () => hits++}, hook: {
      create: () => life[key].create++,
      insert: () => life[key].insert++,
      destroy: () => life[key].destroy++,
      remove: (vnode, rm) => { life[key].remove++; rm(); }
    }}, label);
    // The vnode's `text` is set; the tag and key stay identical across flips.
  }
  function formula(encoding, keys) {
    return h('math', [
      h('annotation-xml', {attrs: {encoding}}, keys.map(k => term(k, 'x')))
    ]);
  }
  const flipMount = document.createElement('div');
  document.body.appendChild(flipMount);
  let flipped = patch(flipMount, formula('application/x-tex', ['a', 'b', 'c', 'd']));
  const mathRefs = {};
  flipped.children[0].children.forEach(v => { mathRefs[v.key] = v.elm; });
  check(mathRefs.a.namespaceURI === MATHML_NS, 'flip start namespace');

  flipped = patch(flipped, formula('TeXT/HtMl', ['a', 'b', 'c', 'd']));
  const htmlRefs = {};
  flipped.children[0].children.forEach(v => { htmlRefs[v.key] = v.elm; });
  for (const key of ['a', 'b', 'c', 'd']) {
    check(htmlRefs[key].namespaceURI === HTML_NS, 'flip to HTML namespace ' + key);
    check(htmlRefs[key] !== mathRefs[key], 'same key/sel/text but new namespace needs new node ' + key);
    check(life[key].create === 2 && life[key].insert === 2 &&
      life[key].destroy === 1 && life[key].remove === 1,
      'namespace flip lifecycle ' + key);
  }
  hits = 0;
  fire(htmlRefs.b);
  check(hits === 1, 'event listener bound once on rebuilt node');

  // Same namespace: identity and listeners survive, even when moving a middle
  // key. The reorder is b,d,a,c so no endpoint-only optimisation can hide it.
  const beforeMove = {};
  flipped.children[0].children.forEach(v => { beforeMove[v.key] = v.elm; });
  const destroysBeforeMove = {};
  for (const key of Object.keys(life)) destroysBeforeMove[key] = life[key].destroy;
  flipped = patch(flipped, formula('TEXT/HTML', ['b', 'd', 'a', 'c']));
  const order = Array.from(flipped.children[0].elm.children).map(e => e.getAttribute('data-term'));
  check(order.join(',') === 'b,d,a,c', 'middle key reorder order ' + order);
  for (const key of ['a', 'b', 'c', 'd']) {
    check(flipped.children[0].children.find(v => v.key === key).elm === beforeMove[key],
      'same namespace keeps identity ' + key);
    check(life[key].destroy === destroysBeforeMove[key], 'no destroy for moved sibling ' + key);
  }
  hits = 0;
  fire(flipped.children[0].elm.children[1]);
  check(hits === 1, 'moved node keeps its single listener');
  fire(flipped.children[0].elm.children[1]);
  check(hits === 2, 'moved node listener not duplicated');

  // Flip back to MathML: every node rebuilt again, all lifecycles balanced.
  flipped = patch(flipped, formula('application/x-tex', ['b', 'd', 'a', 'c']));
  for (const key of ['a', 'b', 'c', 'd']) {
    check(flipped.children[0].children.find(v => v.key === key).elm.namespaceURI === MATHML_NS,
      'flip back to MathML ' + key);
    check(life[key].create === 3 && life[key].insert === 3 &&
      life[key].destroy === 2 && life[key].remove === 2,
      'flip back lifecycle ' + key);
  }
  lines.push('ENCODING_ROUNDTRIP_OK rebuilt=4 per-flip identity=stable reorder=b,d,a,c hooks=balanced');

  // --- 3. An adjacent sibling whose namespace does not change keeps its node
  //         and listener while the annotation subtree is rebuilt.
  let mrowHits = 0;
  const mixed = h('math', [h('mrow', [
    h('mi', {key: 'mi', on: {click: () => mrowHits++}}, 'z'),
    h('annotation-xml', {attrs: {encoding: 'text/html'}}, [
      h('span', {key: 'span', on: {click: () => mrowHits++}}, 's')
    ])
  ])]);
  let mixedTree = patch(document.createElement('div'), mixed);
  const miElm = mixedTree.children[0].children[0].elm;
  const spanElm = mixedTree.children[0].children[1].elm.firstChild;
  mixedTree = patch(mixedTree, h('math', [h('mrow', [
    h('mi', {key: 'mi', on: {click: () => mrowHits++}}, 'Z'),
    h('annotation-xml', {attrs: {encoding: 'application/x-tex'}}, [
      h('span', {key: 'span', on: {click: () => mrowHits++}}, 'S')
    ])
  ])]));
  check(mixedTree.children[0].children[0].elm === miElm, 'unchanged namespace sibling item kept');
  check(mixedTree.children[0].children[1].elm.firstChild !== spanElm,
    'changed namespace child rebuilt');
  check(mixedTree.children[0].children[1].elm.firstChild.namespaceURI === MATHML_NS,
    'changed child namespace');
  mrowHits = 0;
  fire(miElm);
  fire(mixedTree.children[0].children[1].elm.firstChild);
  check(mrowHits === 2, 'siblings have exactly one listener each');
  lines.push('MIXED_SIBLING_OK mi=preserved html-span=rebuilt listeners=1-each');

  // --- 4. toVNode takeover of mixed MathML/HTML/SVG DOM.
  const imported = document.createElement('section');
  imported.innerHTML =
    '<math><mrow><mi>x</mi><mo>+</mo><mn>1</mn></mrow>' +
    '<annotation-xml encoding="text/html"><span>note</span></annotation-xml>' +
    '<annotation-xml encoding="application/x-tex"><mi>raw</mi></annotation-xml>' +
    '</math>' +
    '<svg viewBox="0 0 10 10"><linearGradient gradientUnits="userSpaceOnUse">' +
    '<stop offset="0"/></linearGradient><foreignObject><div>html</div></foreignObject></svg>';
  document.body.appendChild(imported);
  const importedMath = imported.firstChild;
  const importedSvg = imported.lastChild;
  let taken = patch(toVNode(imported), h('section', [
    h('math', [
      h('mrow', [h('mi', 'x'), h('mo', '+'), h('mn', '1')]),
      h('annotation-xml', {attrs: {encoding: 'text/html'}}, [h('span', 'note')]),
      h('annotation-xml', {attrs: {encoding: 'application/x-tex'}}, [h('mi', 'raw')])
    ]),
    h('svg', {attrs: {viewBox: '0 0 10 10'}}, [
      h('linearGradient', {attrs: {gradientUnits: 'userSpaceOnUse'}}, [h('stop', {attrs: {offset: '0'}})]),
      h('foreignObject', [h('div', 'html')])
    ])
  ]));
  check(taken.elm.firstChild === importedMath, 'toVNode math node takeover identity');
  check(taken.elm.lastChild === importedSvg, 'toVNode svg node takeover identity');
  check(taken.elm.lastChild.firstChild.localName === 'linearGradient',
    'takeover keeps case-sensitive SVG name');
  check(taken.elm.lastChild.firstChild.namespaceURI === SVG_NS,
    'takeover keeps SVG namespace');
  check(taken.elm.firstChild.firstChild.namespaceURI === MATHML_NS,
    'takeover keeps MathML descendants');
  check(taken.elm.firstChild.children[1].firstChild.namespaceURI === HTML_NS,
    'takeover keeps annotation HTML child');
  check(taken.elm.firstChild.children[2].firstChild.namespaceURI === MATHML_NS,
    'takeover keeps non-HTML annotation MathML child');

  // First update after takeover, then a reorder, must not re-guess names.
  const inheritedSvg = taken.elm.lastChild;
  const inheritedGradient = inheritedSvg.firstChild;
  let takenUpdates = 0;
  taken = patch(taken, h('section', [
    h('math', [
      h('mrow', [h('mi', {on: {click: () => takenUpdates++}}, 'y'), h('mo', '-'), h('mn', '2')]),
      h('annotation-xml', {attrs: {encoding: 'text/html'}}, [h('span', 'note 2')]),
      h('annotation-xml', {attrs: {encoding: 'text/plain'}}, [h('mi', 'raw')])
    ]),
    h('svg', {attrs: {viewBox: '0 0 20 20'}}, [
      h('linearGradient', {attrs: {gradientUnits: 'objectBoundingBox'}}, [h('stop', {attrs: {offset: '1'}})]),
      h('foreignObject', [h('div', 'html 2')])
    ])
  ]));
  check(taken.elm.lastChild === inheritedSvg && taken.elm.lastChild.firstChild === inheritedGradient,
    'takeover first update keeps SVG descendants');
  check(inheritedGradient.localName === 'linearGradient' &&
    inheritedGradient.namespaceURI === SVG_NS, 'takeover first update keeps SVG name');
  check(taken.elm.firstChild.firstChild.firstChild.namespaceURI === MATHML_NS,
    'takeover first update keeps MathML mi');
  check(taken.elm.firstChild.children[2].firstChild.namespaceURI === MATHML_NS,
    'takeover encoding switch follows rule');
  fire(taken.elm.firstChild.firstChild.firstChild);
  check(takenUpdates === 1, 'takeover update listener');
  // Reorder request/unmatched middle keys under the taken-over math subtree.
  const miBefore = taken.elm.firstChild.firstChild.firstChild;
  taken = patch(taken, h('section', [
    h('math', [
      h('mrow', [h('mn', '2'), h('mo', '-'), h('mi', 'y')]),
      h('annotation-xml', {attrs: {encoding: 'text/html'}}, [h('span', 'note 2')]),
      h('annotation-xml', {attrs: {encoding: 'text/plain'}}, [h('mi', 'raw')])
    ]),
    h('svg', {attrs: {viewBox: '0 0 20 20'}}, [
      h('linearGradient', {attrs: {gradientUnits: 'objectBoundingBox'}}, [h('stop', {attrs: {offset: '1'}})]),
      h('foreignObject', [h('div', 'html 2')])
    ])
  ]));
  check(taken.elm.firstChild.firstChild.children[2] === miBefore,
    'takeover reorder keeps MathML node identity');
  check(taken.elm.firstChild.firstChild.children[0].namespaceURI === MATHML_NS,
    'takeover reorder namespace');
  check(taken.elm.lastChild.firstChild.localName === 'linearGradient',
    'takeover reorder SVG name');
  lines.push('TOVNODE_MIXED_OK math=preserved svg-names=case-sensitive first-update=stable reorder=stable');

  // --- 5. Ordinary HTML, existing SVG calls and explicit namespaces still work.
  const plain = patch(document.createElement('div'), h('div', [
    h('p', [h('strong', 'text')]),
    h('svg', [h('g', [h('circle', {attrs: {r: 3}})]), h('foreignObject', [h('div', 'html')])])
  ]));
  check(plain.elm.namespaceURI === HTML_NS, 'ordinary HTML root');
  check(plain.elm.firstChild.namespaceURI === HTML_NS, 'ordinary HTML child');
  check(plain.elm.children[1].namespaceURI === SVG_NS, 'existing SVG call');
  check(plain.elm.children[1].firstChild.firstChild.namespaceURI === SVG_NS, 'SVG nested call');
  check(plain.elm.children[1].children[1].firstChild.namespaceURI === HTML_NS, 'existing foreignObject');
  const tov = toVNode(importedSvg);
  check(tov.sel === 'svg', 'toVNode svg selector');
  check(tov.data.ns === SVG_NS, 'toVNode svg namespace');
  check(tov.children[0].sel === 'linearGradient', 'toVNode keeps SVG case');
  lines.push('COMPAT_OK html=HTML svg=SVG foreignObject=HTML explicit-ns=present toVNode-svg=case-kept');

  return lines;
}
