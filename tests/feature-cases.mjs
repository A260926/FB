// Feature cases for highlight.js zero-width interactive code widgets
// (data-code-widget markers such as clickable breakpoints / annotation marks).
//
// This module is loaded by task_support/feature.html inside a real Chromium
// page and must export `async run(check)`. `check(condition, message)` is the
// page-owned assertion counter (see task_support/feature.html); a failed check
// throws and is reported as FAIL by the harness.
//
// The implementation under test lives in src/highlight.js +
// src/lib/code_widgets.js and is served from the prepared browser build
// (.task-build, produced by `node task_support/prepare.mjs`), mirroring
// task_support/baseline.html.

import hljs from '../.task-build/src/highlight.js';
import xmlLanguage from '../.task-build/src/languages/xml.js';
import javascriptLanguage from '../.task-build/src/languages/javascript.js';
import {
  collectCodeWidgets,
  logicalToDomPoint,
  setLogicalSelection,
  selectionLogicalEndpoints
} from '../.task-build/src/lib/code_widgets.js';

hljs.registerLanguage('xml', xmlLanguage);
hljs.registerLanguage('javascript', javascriptLanguage);

const WIDGET_SELECTOR = '[data-code-widget]';

/**
 * Build a real DOM `<code>` fixture: body text is split at the marker logical
 * offsets and the *same* marker element objects are inserted there.
 *
 * @param {Document} doc
 * @param {{ language: string, body: string, markers: Array<{id:string, offset:number, el:HTMLElement}> }} spec
 * @returns {HTMLElement}
 */
function buildCodeFixture(doc, { language, body, markers }) {
  const code = doc.createElement('code');
  code.className = `hljs language-${language}`;
  const ordered = [...markers].sort((a, b) => (a.offset - b.offset) || 0);
  let cursor = 0;
  for (const marker of ordered) {
    if (marker.offset > cursor) {
      code.appendChild(doc.createTextNode(body.slice(cursor, marker.offset)));
    }
    cursor = marker.offset;
    code.appendChild(marker.el);
  }
  if (cursor < body.length) {
    code.appendChild(doc.createTextNode(body.slice(cursor)));
  }
  doc.body.appendChild(code);
  return code;
}

/**
 * Create a widget marker element (a zero-width interactive node).
 *
 * @param {Document} doc
 * @param {string} id
 * @param {{ tag?: string, attrs?: Record<string,string>, children?: Node[] }} [spec]
 * @returns {HTMLElement}
 */
function createWidget(doc, id, { tag = 'span', attrs = {}, children = [] } = {}) {
  const el = doc.createElement(tag);
  el.setAttribute('data-code-widget', id);
  el.setAttribute('data-marker-id', id);
  for (const [name, value] of Object.entries(attrs)) {
    el.setAttribute(name, value);
  }
  for (const child of children) {
    el.appendChild(child);
  }
  return el;
}

/**
 * Join every body text node under `root` while skipping widget subtrees.
 *
 * @param {Element} root
 * @returns {string}
 */
function bodyTextFromDom(root) {
  return collectCodeWidgets(root, WIDGET_SELECTOR).body;
}

/**
 * CSS class chain (outermost-first concatenation) covering the body character
 * at a logical offset, by mapping the offset to a real DOM text point.
 *
 * @param {Element} root
 * @param {number} offset
 * @returns {string}
 */
function classesAtOffset(root, offset) {
  const collected = collectCodeWidgets(root, WIDGET_SELECTOR);
  const point = logicalToDomPoint(root, offset, collected);
  let node = point.node.nodeType === Node.TEXT_NODE ? point.node.parentNode : point.node;
  const classes = [];
  while (node && node !== root) {
    if (node.nodeType === Node.ELEMENT_NODE && node.getAttribute('class')) {
      classes.push(node.getAttribute('class'));
    }
    node = node.parentNode;
  }
  return classes.join(' ');
}

/**
 * Run all feature assertions.
 *
 * @param {(condition: unknown, message?: string) => void} check
 */
export async function run(check) {
  const ok = (condition, message) => check(Boolean(condition), message);
  const doc = document;

  ok(doc && doc.body && typeof doc.createTextNode === 'function', 'real DOM document available');

  // ---------------------------------------------------------------------------
  // 1. The shared example: a cross-line HTML comment, an embedded <script>
  //    language (JavaScript via subLanguage), a marker inside a JS string, and
  //    TWO ADJACENT markers at the start of a cross-line JS block comment.
  // ---------------------------------------------------------------------------
  const body = [
    '<!-- 跨行注释：断点标记落在注释文本中间',
    '     第二行仍然属于同一条 HTML 注释 -->',
    '<!DOCTYPE html>',
    '<html lang="zh">',
    '<head><meta charset="utf-8"><title>预览</title></head>',
    '<body>',
    '  <h1>Code Preview</h1>',
    '  <script>',
    '    const answer = 42;',
    '    const message = "hello world";',
    '    /* 相邻标记组紧贴在块注释开头',
    '       注释跨越多行，词法状态不得因标记而重置 */',
    '    function add(a, b) {',
    '      return a + b;',
    '    }',
    '  </script>',
    '</body>',
    '</html>'
  ].join('\n');

  const indexOf = (needle, from = 0) => body.indexOf(needle, from);
  const htmlCommentAnchor = indexOf('断点标记落在注释文本中间');
  const htmlCommentLine2 = indexOf('第二行仍然属于同一条');
  const stringLiteralStart = indexOf('"hello world"');
  const stringMarkerOffset = stringLiteralStart + 1 + 'hello'.length; // between hello and world
  const blockCommentStart = indexOf('/* 相邻标记组');
  const adjacentOffset = blockCommentStart + 2; // right after `/*`
  const blockCommentTail = indexOf('注释跨越多行');

  // Marker objects are created up front so listeners/state attach to the very
  // same nodes that highlightElement will move around.
  const formInput = doc.createElement('input');
  formInput.type = 'checkbox';
  formInput.className = 'widget-form-input';
  formInput.checked = true; // runtime form state that must survive re-highlight

  const markers = {
    'bp-start': createWidget(doc, 'bp-start', {
      tag: 'label',
      attrs: { title: 'start-of-code', 'data-note': 'body-start' },
      children: [formInput, doc.createTextNode(' 起点')]
    }),
    'bp-comment': createWidget(doc, 'bp-comment', {
      attrs: { title: 'breakpoint-in-html-comment', 'data-note': 'comment' }
    }),
    'bp-string': createWidget(doc, 'bp-string', {
      attrs: { title: 'breakpoint-in-string', 'data-note': 'string' }
    }),
    'bp-adj-a': createWidget(doc, 'bp-adj-a', {
      attrs: { title: 'adjacent-a', 'data-note': 'adjacent' }
    }),
    'bp-adj-b': createWidget(doc, 'bp-adj-b', {
      attrs: { title: 'adjacent-b', 'data-note': 'adjacent' }
    }),
    'bp-end': createWidget(doc, 'bp-end', {
      attrs: { title: 'end-of-code', 'data-note': 'body-end' }
    })
  };
  // A JS expando property plus the checkbox state must survive node moves.
  markers['bp-start'].userWidgetState = 'alive';
  const markerCount = Object.keys(markers).length;

  const clickCounts = Object.fromEntries(Object.keys(markers).map((id) => [id, 0]));
  for (const [id, el] of Object.entries(markers)) {
    el.addEventListener('click', () => { clickCounts[id] += 1; });
  }

  const code = buildCodeFixture(doc, {
    language: 'xml',
    body,
    markers: [
      { id: 'bp-start', offset: 0, el: markers['bp-start'] },
      { id: 'bp-comment', offset: htmlCommentAnchor + 3, el: markers['bp-comment'] },
      { id: 'bp-string', offset: stringMarkerOffset, el: markers['bp-string'] },
      { id: 'bp-adj-a', offset: adjacentOffset, el: markers['bp-adj-a'] },
      { id: 'bp-adj-b', offset: adjacentOffset, el: markers['bp-adj-b'] },
      { id: 'bp-end', offset: body.length, el: markers['bp-end'] }
    ]
  });

  // ---- 1a. Lexical result must equal a plain highlight of the body ----------
  const plainResult = hljs.highlight(body, { language: 'xml', ignoreIllegals: true });
  const firstResult = hljs.highlightElement(code, { widgetSelector: WIDGET_SELECTOR });

  ok(firstResult && typeof firstResult.value === 'string', 'highlightElement returns the highlight result in widget mode');
  ok(firstResult.value === plainResult.value, 'body lexes to exactly the same HTML/tokens as plain hljs.highlight(body)');
  ok(firstResult.illegal === false, 'rich example has no illegal lexemes around markers');
  ok(code.dataset.highlighted === 'yes', 'element is marked highlighted');
  ok(bodyTextFromDom(code) === body, 'rendered DOM body text equals source; marker visible text is excluded from lexing');

  // ---- 1b. Token classification survives markers inside comments/strings ----
  ok(/hljs-comment/.test(classesAtOffset(code, htmlCommentAnchor + 4)), 'marker inside cross-line HTML comment: surrounding text is hljs-comment');
  ok(/hljs-comment/.test(classesAtOffset(code, htmlCommentLine2 + 1)), 'second line of the cross-line HTML comment keeps comment lexical state');
  ok(/hljs-string/.test(classesAtOffset(code, stringLiteralStart + 2)), 'prefix of the JS string is hljs-string');
  ok(/hljs-string/.test(classesAtOffset(code, indexOf('world') + 1)), 'suffix of the JS string after the marker is still hljs-string (state not reset)');
  ok(/hljs-keyword/.test(classesAtOffset(code, indexOf('const answer') + 2)), 'embedded JS `const` is highlighted as keyword');
  ok(/hljs-number/.test(classesAtOffset(code, indexOf('42') + 1)), 'embedded JS number 42 is highlighted as number');
  ok(/hljs-keyword/.test(classesAtOffset(code, indexOf('function add') + 2)), 'embedded JS `function` is highlighted as keyword');
  ok(/hljs-keyword/.test(classesAtOffset(code, indexOf('return a + b') + 2)), 'embedded JS `return` is highlighted as keyword');
  ok(/hljs-comment/.test(classesAtOffset(code, blockCommentTail + 1)), 'tail of the cross-line JS block comment stays hljs-comment after the adjacent markers');
  ok(code.querySelector('span.language-javascript') !== null, 'embedded language is rendered as a nested language-javascript token tree');
  ok(code.querySelector('span.hljs-tag') !== null, 'host XML/HTML tags are highlighted');

  // ---- 1c. Split token spans still reconstruct the exact token text --------
  const htmlCommentMarker = code.querySelector('[data-marker-id="bp-comment"]');
  const htmlPrev = htmlCommentMarker.previousElementSibling;
  const htmlNext = htmlCommentMarker.nextElementSibling;
  ok(htmlPrev && htmlPrev.className.includes('hljs-comment'), 'HTML comment split: prefix span keeps hljs-comment class');
  ok(htmlNext && htmlNext.className.includes('hljs-comment'), 'HTML comment split: suffix span keeps hljs-comment class');
  ok((htmlPrev.textContent + htmlNext.textContent) === body.slice(
    indexOf('<!--'), indexOf('-->') + 3
  ), 'split HTML comment spans reconstruct the full comment token text');

  const stringMarkerLive = code.querySelector('[data-marker-id="bp-string"]');
  const strPrev = stringMarkerLive.previousElementSibling;
  const strNext = stringMarkerLive.nextElementSibling;
  ok(strPrev && strPrev.className.includes('hljs-string') && strPrev.textContent === '"hello', 'string marker splits prefix span with exact text');
  ok(strNext && strNext.className.includes('hljs-string') && strNext.textContent === ' world"', 'string marker splits suffix span with exact text');
  ok(strPrev.textContent + strNext.textContent === '"hello world"', 'split string spans reconstruct the exact string token text');

  // The adjacent pair splits the JS block comment once around the group.
  const adjALive = code.querySelector('[data-marker-id="bp-adj-a"]');
  const adjBLive = code.querySelector('[data-marker-id="bp-adj-b"]');
  ok(adjALive === markers['bp-adj-a'] && adjBLive === markers['bp-adj-b'], 'adjacent markers are the original node objects');
  ok(adjALive.nextSibling === adjBLive, 'the two adjacent markers are consecutive siblings (no cloned wrapper between them)');
  ok(adjALive.parentElement === adjBLive.parentElement, 'adjacent markers share the same parent');
  const commentPrefix = adjALive.previousElementSibling;
  const commentSuffix = adjBLive.nextElementSibling;
  ok(commentPrefix && commentPrefix.className.includes('hljs-comment') && commentPrefix.textContent === '/*', 'adjacent group: comment prefix span is `/*` with hljs-comment');
  ok(commentSuffix && commentSuffix.className.includes('hljs-comment') && commentSuffix.textContent.includes('注释跨越多行') && commentSuffix.textContent.endsWith('*/'), 'adjacent group: comment suffix span keeps the cross-line tail and closing */');
  ok((commentPrefix.textContent + commentSuffix.textContent).includes('\n'), 'split block comment still spans the newline (cross-line state preserved)');

  // ---- 2. Node identity, attributes, form state and click counts -------------
  for (const id of Object.keys(markers)) {
    const live = code.querySelector(`[data-marker-id="${id}"]`);
    ok(live === markers[id], `marker ${id} was reinserted as the SAME object (no clone/copy)`);
  }
  ok(code.querySelectorAll('[data-code-widget]').length === markerCount, 'exactly one live node per marker (no duplicated markers)');
  ok(markers['bp-comment'].getAttribute('title') === 'breakpoint-in-html-comment', 'marker attributes survive re-highlight');
  ok(markers['bp-start'].getAttribute('data-note') === 'body-start', 'marker data attributes survive re-highlight');
  ok(markers['bp-start'].userWidgetState === 'alive', 'marker JS expando state survives node move');

  const liveFormInput = code.querySelector('input.widget-form-input');
  ok(liveFormInput === formInput, 'form control inside marker is the same input object');
  ok(liveFormInput.checked === true, 'checkbox form state (checked) is preserved');

  // Markers must never be recursively highlighted: no highlight spans inside.
  for (const id of ['bp-comment', 'bp-string', 'bp-adj-a', 'bp-adj-b', 'bp-end']) {
    const el = markers[id];
    ok(el.querySelectorAll('.hljs-keyword,.hljs-comment,.hljs-string,.hljs-number,.hljs-tag').length === 0, `marker ${id} subtree is not recursively highlighted`);
  }

  // Real clicks through the real DOM; listeners were attached to the objects.
  markers['bp-comment'].click();
  markers['bp-adj-a'].click();
  markers['bp-adj-b'].click();
  markers['bp-start'].click();
  markers['bp-string'].click();
  markers['bp-end'].click();
  ok(clickCounts['bp-comment'] === 1, 'click on bp-comment fires its handler exactly once');
  ok(clickCounts['bp-adj-a'] === 1, 'click on adjacent marker A fires its handler once');
  ok(clickCounts['bp-adj-b'] === 1, 'click on adjacent marker B fires its handler once');
  ok(clickCounts['bp-start'] === 1 && clickCounts['bp-string'] === 1 && clickCounts['bp-end'] === 1, 'other markers each receive their click');

  // ---------------------------------------------------------------------------
  // 3. Selection direction + logical-position restoration across a SECOND
  //    highlight, including marker-adjacent endpoints.
  // ---------------------------------------------------------------------------
  const selStart = stringMarkerOffset;   // marker position inside the string
  const selEnd = adjacentOffset;         // the adjacent-marker group position
  setLogicalSelection(code, selStart, selEnd, WIDGET_SELECTOR, doc, true /* backward */);
  const beforeSelection = selectionLogicalEndpoints(code, WIDGET_SELECTOR, doc);
  ok(beforeSelection && beforeSelection.anchor === selEnd && beforeSelection.focus === selStart, 'test selection: backward anchor is the later logical offset');
  ok(beforeSelection.backward === true, 'test selection direction is backward (right-to-left)');

  // Structural signature of highlight spans before the second pass.
  const spanSignature = (root) => [...root.querySelectorAll('span')]
    .map((s) => s.getAttribute('class') || '')
    .filter((c) => /hljs-|language-/.test(c))
    .join('|');
  const signatureBeforeSecond = spanSignature(code);
  const hljsSpanCountBefore = code.querySelectorAll('span[class*="hljs-"]').length;

  hljs.highlightElement(code, { widgetSelector: WIDGET_SELECTOR }); // second consecutive highlight

  const afterSelection = selectionLogicalEndpoints(code, WIDGET_SELECTOR, doc);
  ok(afterSelection && afterSelection.anchor === selEnd, 'selection anchor restored at its logical offset after re-highlight');
  ok(afterSelection && afterSelection.focus === selStart, 'selection focus restored at its logical offset after re-highlight');
  ok(afterSelection && afterSelection.backward === true, 'selection DIRECTION (backward) preserved across re-highlight');

  // Handlers still work on the same objects after the second rebuild: clicking
  // the adjacent pair again must accumulate on the original listeners.
  markers['bp-adj-a'].click();
  markers['bp-adj-b'].click();
  ok(clickCounts['bp-adj-a'] === 2 && clickCounts['bp-adj-b'] === 2, 'click counts accumulate on the preserved marker objects after re-highlight');
  ok(clickCounts['bp-comment'] === 1, 'unclicked-again marker keeps its prior count');

  for (const id of Object.keys(markers)) {
    ok(code.querySelector(`[data-marker-id="${id}"]`) === markers[id], `marker ${id} identity survives the second highlight`);
  }
  ok(code.querySelectorAll('[data-code-widget]').length === markerCount, 'still exactly one node per marker after second highlight');
  ok(formInput.checked === true && code.contains(formInput), 'form state still preserved after second highlight');
  ok(adjALive.nextSibling === adjBLive || code.querySelector('[data-marker-id="bp-adj-a"]').nextSibling === code.querySelector('[data-marker-id="bp-adj-b"]'), 'adjacent markers stay adjacent after second highlight');
  ok(bodyTextFromDom(code) === body, 'body text still exact after second highlight');

  // ---------------------------------------------------------------------------
  // 4. A THIRD highlight must not accumulate old highlight spans as structure.
  // ---------------------------------------------------------------------------
  hljs.highlightElement(code, { widgetSelector: WIDGET_SELECTOR });
  const signatureAfterThird = spanSignature(code);
  const hljsSpanCountAfter = code.querySelectorAll('span[class*="hljs-"]').length;
  ok(hljsSpanCountAfter === hljsSpanCountBefore, 'highlight span count is stable across repeated highlights (no nested accumulation)');
  ok(signatureAfterThird === signatureBeforeSecond, 'highlight span class signature is identical after another re-highlight');
  ok(!code.innerHTML.includes('hljs-hljs-'), 'old highlight spans are never re-parsed as body structure');
  ok(code.querySelectorAll('[data-code-widget]').length === markerCount, 'marker count stable after third highlight');
  ok(bodyTextFromDom(code) === body, 'body text still exact after third highlight');

  // ---------------------------------------------------------------------------
  // 5. Edge fixture: selection at both body ends and at a marker-adjacent
  //    position on a plain JavaScript snippet, restored across re-highlight.
  // ---------------------------------------------------------------------------
  const edgeBody = 'const edgeValue = 7; // end';
  const edgeMarkers = [
    createWidget(doc, 'edge-start', { attrs: { 'data-note': 'edge-start' } }),
    createWidget(doc, 'edge-mid', { attrs: { 'data-note': 'edge-mid' } }),
    createWidget(doc, 'edge-end', { attrs: { 'data-note': 'edge-end' } })
  ];
  const edgeMidOffset = edgeBody.indexOf('='); // boundary right before `=`
  const edgeCode = buildCodeFixture(doc, {
    language: 'javascript',
    body: edgeBody,
    markers: [
      { id: 'edge-start', offset: 0, el: edgeMarkers[0] },
      { id: 'edge-mid', offset: edgeMidOffset, el: edgeMarkers[1] },
      { id: 'edge-end', offset: edgeBody.length, el: edgeMarkers[2] }
    ]
  });
  hljs.highlightElement(edgeCode, { widgetSelector: WIDGET_SELECTOR });
  ok(/hljs-keyword/.test(classesAtOffset(edgeCode, edgeBody.indexOf('const') + 2)), 'edge fixture: const highlighted with marker at body start');
  ok(/hljs-number/.test(classesAtOffset(edgeCode, edgeBody.indexOf('7') + 1)), 'edge fixture: number 7 highlighted');

  // Forward full-range selection (both body ends).
  setLogicalSelection(edgeCode, 0, edgeBody.length, WIDGET_SELECTOR, doc, false);
  const edgeFullBefore = selectionLogicalEndpoints(edgeCode, WIDGET_SELECTOR, doc);
  hljs.highlightElement(edgeCode, { widgetSelector: WIDGET_SELECTOR });
  const edgeFullAfter = selectionLogicalEndpoints(edgeCode, WIDGET_SELECTOR, doc);
  ok(edgeFullBefore.anchor === 0 && edgeFullBefore.focus === edgeBody.length && edgeFullBefore.backward === false, 'edge: full-range selection spans both body ends');
  ok(edgeFullAfter.anchor === 0 && edgeFullAfter.focus === edgeBody.length && edgeFullAfter.backward === false, 'edge: full-range selection at body ends restored forward');
  ok(edgeCode.querySelector('[data-marker-id="edge-start"]') === edgeMarkers[0] && edgeCode.querySelector('[data-marker-id="edge-end"]') === edgeMarkers[2], 'edge: end markers keep identity across re-highlight');

  // Backward selection ending at the mid marker-adjacent boundary and the start.
  setLogicalSelection(edgeCode, 0, edgeMidOffset, WIDGET_SELECTOR, doc, true);
  hljs.highlightElement(edgeCode, { widgetSelector: WIDGET_SELECTOR });
  const edgeBackAfter = selectionLogicalEndpoints(edgeCode, WIDGET_SELECTOR, doc);
  ok(edgeBackAfter.anchor === edgeMidOffset && edgeBackAfter.focus === 0 && edgeBackAfter.backward === true, 'edge: backward marker-adjacent selection restored with direction');
  ok(edgeCode.querySelector('[data-marker-id="edge-mid"]') === edgeMarkers[1], 'edge: mid marker identity preserved');

  // ---------------------------------------------------------------------------
  // 6. API robustness: selector-string shorthand and the stock no-option path.
  // ---------------------------------------------------------------------------
  const shorthand = createWidget(doc, 'short', { attrs: { 'data-code-widget': 'short' } });
  const shortCode = buildCodeFixture(doc, {
    language: 'javascript',
    body: 'let short = 1;',
    markers: [{ id: 'short', offset: 4, el: shorthand }]
  });
  hljs.highlightElement(shortCode, '[data-code-widget]'); // string option shorthand
  ok(shortCode.querySelector('[data-marker-id="short"]') === shorthand, 'selector-string option shorthand works and preserves the marker');
  ok(/hljs-keyword/.test(shortCode.innerHTML), 'shorthand path still highlights tokens');

  const plainCode = doc.createElement('code');
  plainCode.className = 'language-javascript';
  plainCode.textContent = 'const plain = true;';
  doc.body.appendChild(plainCode);
  hljs.highlightElement(plainCode); // stock path, no widget option
  ok(plainCode.dataset.highlighted === 'yes' && plainCode.querySelector('.hljs-keyword') !== null, 'stock highlightElement without widget option keeps working');

  // A widget block without the configured selector must remain untouched by the
  // widget pipeline (the explicit option is what opts in).
  const ignored = doc.createElement('code');
  ignored.className = 'language-javascript';
  ignored.textContent = 'const ignored = 0;';
  doc.body.appendChild(ignored);
  hljs.highlightElement(ignored, { widgetSelector: '[data-does-not-exist]' });
  ok(ignored.querySelector('.hljs-keyword') !== null, 'non-matching widget selector still highlights the body normally');

  // Give the page a moment to flush any queued tasks; all assertions are sync.
  await Promise.resolve();
}

export default run;
