// Real-browser (and happy-dom) entry for the hotkey browser checks.
// Loaded by support/run.mjs together with the transpiled src bundle.
// Every assertion appends a PASS line to #results; the final line carries the
// `BASELINE PASS` marker that support/run.mjs looks for. This file stays
// synchronous apart from the outer async wrapper so --dump-dom captures the
// complete report without relying on virtual-time timer advancement.
(async () => {
  const lines = []
  let count = 0
  const clicks = []
  const fireReports = []

  function check(ok, message) {
    if (!ok) throw new Error(message)
    count += 1
    lines.push('PASS ' + message)
  }

  const {install, uninstall, SequenceTracker} = appRequire('/src/index.ts')
  const results = document.getElementById('results')
  function flush() {
    results.textContent = lines.join('\n')
  }

  // ---- event / DOM helpers -------------------------------------------------
  function key(target, k, extra = {}) {
    const event = new KeyboardEvent('keydown', {
      key: k,
      bubbles: true,
      cancelable: true,
      composed: true,
      ...extra
    })
    target.dispatchEvent(event)
    return event
  }

  function trackClicks(element, label) {
    element.addEventListener('click', () => clicks.push(label || element.id))
  }

  function trackFire(element, label) {
    element.addEventListener('hotkey-fire', event => {
      fireReports.push({
        id: label || element.id,
        path: event.detail.path.map(String),
        cancelable: event.cancelable
      })
    })
  }

  const installed = []
  function bind(element, hotkey, label) {
    install(element, hotkey)
    installed.push(element)
    trackClicks(element, label)
    trackFire(element, label)
    return element
  }

  function clicksSince(index, id) {
    return clicks.slice(index).filter(clickedId => clickedId === id)
  }

  function lastFireFor(id) {
    for (let i = fireReports.length - 1; i >= 0; i -= 1) {
      if (fireReports[i].id === id) return fireReports[i]
    }
    return null
  }

  function assertRealPath(event, realTarget, host, label, expectShadow = false) {
    const path = typeof event.composedPath === 'function' ? event.composedPath() : []
    check(path.length > 0, label + ' composedPath is available')
    check(path[0] === realTarget, label + ' path[0] is the real input node, not the retargeted target')
    check(path.includes(host), label + ' composed path crosses the expected host/ancestor')
    if (expectShadow) {
      check(path.some(node => node && node.nodeType === 11), label + ' composed path includes the open shadow/fragment root')
    }
  }

  try {
    const fixture = document.getElementById('fixture')

    // =======================================================================
    // Phase 0: ordinary single-document regression (mirrors the original
    // browser-case, with distinct ids so later shadow bindings share the trie
    // without colliding).
    // =======================================================================
    fixture.innerHTML =
      '<button id="reg-single" type="button">Reg Single</button>' +
      '<button id="reg-seq" type="button">Reg Sequence</button>' +
      '<textarea id="reg-edit"></textarea>' +
      '<button id="reg-scoped" type="button" data-hotkey-scope="reg-edit">Reg Scoped</button>'

    const regSingle = document.getElementById('reg-single')
    const regSeq = document.getElementById('reg-seq')
    const regEdit = document.getElementById('reg-edit')
    const regScoped = document.getElementById('reg-scoped')

    bind(regSingle, 'Control+j')
    let event = key(document.body, 'j', {ctrlKey: true})
    check(clicks.at(-1) === 'reg-single' && event.defaultPrevented,
      'regression: global shortcut clicks and prevents default')

    bind(regScoped, 'Control+k')
    regEdit.focus()
    check(regEdit.getRootNode().activeElement === regEdit, 'regression: textarea receives real focus')
    event = key(regEdit, 'k', {ctrlKey: true})
    check(clicks.at(-1) === 'reg-scoped' && event.defaultPrevented,
      'regression: scoped textarea shortcut uses the real input')

    bind(regSeq, 'g i')
    let firedPath
    regSeq.addEventListener('hotkey-fire', e => { firedPath = e.detail.path.join(' ') })
    key(document.body, 'g')
    event = key(document.body, 'i')
    check(clicks.at(-1) === 'reg-seq' && firedPath === 'g i',
      'regression: two-key sequence reports exact path')
    check(lastFireFor('reg-seq').cancelable === true, 'regression: hotkey-fire is cancelable')

    uninstall(regSingle)
    installed.splice(installed.indexOf(regSingle), 1)
    const beforeUninstall = clicks.length
    key(document.body, 'j', {ctrlKey: true})
    check(clicks.length === beforeUninstall, 'regression: uninstall removes a normal binding')

    uninstall(regSeq)
    uninstall(regScoped)
    installed.splice(0, installed.length)

    // =======================================================================
    // Phase 1: nested open shadow roots + slot + same-named editors.
    // =======================================================================
    fixture.innerHTML =
      '<section id="doc-comp" class="comp">' +
        '<h2>Document component</h2>' +
        '<textarea id="editor" aria-label="document editor"></textarea>' +
        '<button id="doc-k" type="button" data-hotkey-scope="editor">Doc K</button>' +
        '<button id="doc-gi" type="button" data-hotkey-scope="editor">Doc g i</button>' +
      '</section>' +
      '<button id="global-j" type="button">Global Control+J</button>' +
      '<button id="global-seq" type="button">Global g h</button>' +
      '<button id="global-k" type="button">Global Control+K (unscoped)</button>' +
      '<button id="comma-btn" type="button">Comma aliases q,w</button>' +
      '<div id="rich" contenteditable="true"><span id="rich-span">rich editing descendant</span></div>' +
      '<button id="rich-k" type="button" data-hotkey-scope="rich">Rich K</button>' +
      '<button id="rich-gi" type="button" data-hotkey-scope="rich">Rich g i</button>' +
      '<div id="rich-noid" contenteditable="true"><span id="noid-span">editable host without id</span></div>' +
      '<div id="focus-rich" contenteditable="true" data-hotkey-scope="focus-rich"><span id="focus-rich-span">focus action target</span></div>' +
      '<div id="rich2" contenteditable="true">' +
        '<span id="rich2-text">editable ancestor text</span>' +
        '<span id="island" contenteditable="false"><span id="island-inner">non-editable island</span></span>' +
      '</div>' +
      '<button id="rich2-q" type="button" data-hotkey-scope="rich2">Rich2 Control+Q</button>' +
      '<button id="light-k" type="button" data-hotkey-scope="light-editor">Slotted light K</button>' +
      '<button id="light-gi" type="button" data-hotkey-scope="light-editor">Slotted light g i</button>' +
      '<div id="comp-a"></div>' +
      '<div id="comp-b"></div>'

    const docEditor = document.querySelector('#doc-comp textarea#editor')
    const docK = document.getElementById('doc-k')
    const docGi = document.getElementById('doc-gi')
    const globalJ = document.getElementById('global-j')
    const globalSeq = document.getElementById('global-seq')
    const globalK = document.getElementById('global-k')
    const commaBtn = document.getElementById('comma-btn')
    const rich = document.getElementById('rich')
    const richSpan = document.getElementById('rich-span')
    const richK = document.getElementById('rich-k')
    const richGi = document.getElementById('rich-gi')
    const noidSpan = document.getElementById('noid-span')
    const focusRich = document.getElementById('focus-rich')
    const focusRichSpan = document.getElementById('focus-rich-span')
    const rich2 = document.getElementById('rich2')
    const rich2Text = document.getElementById('rich2-text')
    const islandInner = document.getElementById('island-inner')
    const rich2Q = document.getElementById('rich2-q')
    const lightK = document.getElementById('light-k')
    const lightGi = document.getElementById('light-gi')
    const compA = document.getElementById('comp-a')
    const compB = document.getElementById('comp-b')

    // Shadow component A: one open root with the same id="editor" contract,
    // plus a second, deeper open shadow root (multi-layer nesting).
    const rootA = compA.attachShadow({mode: 'open'})
    rootA.innerHTML =
      '<section class="comp"><h2>Shadow A</h2>' +
        '<textarea id="editor"></textarea>' +
        '<button id="a-k" type="button" data-hotkey-scope="editor">A K</button>' +
        '<button id="a-gi" type="button" data-hotkey-scope="editor">A g i</button>' +
        '<div id="comp-a-deep"></div>' +
      '</section>'
    const aEditor = rootA.querySelector('textarea#editor')
    const aK = rootA.getElementById('a-k')
    const aGi = rootA.getElementById('a-gi')
    const deepHost = rootA.getElementById('comp-a-deep')
    const rootA2 = deepHost.attachShadow({mode: 'open'})
    rootA2.innerHTML =
      '<section class="comp"><h2>Shadow A inner</h2>' +
        '<textarea id="editor"></textarea>' +
        '<button id="a2-k" type="button" data-hotkey-scope="editor">A2 K</button>' +
        '<button id="a2-gi" type="button" data-hotkey-scope="editor">A2 g i</button>' +
      '</section>'
    const a2Editor = rootA2.querySelector('textarea#editor')
    const a2K = rootA2.getElementById('a2-k')
    const a2Gi = rootA2.getElementById('a2-gi')

    // Shadow component B: same contract in another root, with a slot that
    // receives a light-DOM textarea owned by the Document.
    const rootB = compB.attachShadow({mode: 'open'})
    rootB.innerHTML =
      '<section class="comp"><h2>Shadow B</h2>' +
        '<textarea id="editor"></textarea>' +
        '<button id="b-k" type="button" data-hotkey-scope="editor">B K</button>' +
        '<button id="b-gi" type="button" data-hotkey-scope="editor">B g i</button>' +
        '<slot></slot>' +
      '</section>'
    const bEditor = rootB.querySelector('textarea#editor')
    const bK = rootB.getElementById('b-k')
    const bGi = rootB.getElementById('b-gi')
    const lightEditor = document.createElement('textarea')
    lightEditor.id = 'light-editor'
    lightEditor.setAttribute('aria-label', 'slotted light DOM editor')
    compB.appendChild(lightEditor)

    // A movable same-named input used by the cross-root movement scenario.
    const mover = document.createElement('textarea')
    mover.id = 'editor'
    mover.setAttribute('aria-label', 'movable editor')
    rootA.appendChild(mover)

    // Bindings. Scoped Control+K candidates share one trie leaf so the root +
    // scope filter is what selects the unique winner; the unscoped global K is
    // registered last and wins for non-input Control+K via last-registration.
    bind(globalJ, 'Control+j')
    bind(globalSeq, 'g h')
    bind(docK, 'Control+k')
    bind(docGi, 'g i')
    bind(aK, 'Control+k')
    bind(aGi, 'g i')
    bind(a2K, 'Control+k')
    bind(a2Gi, 'g i')
    bind(bK, 'Control+k')
    bind(bGi, 'g i')
    bind(lightK, 'Control+k')
    bind(lightGi, 'g i')
    bind(richK, 'Control+k')
    bind(richGi, 'g i')
    bind(rich2Q, 'Control+q')
    bind(commaBtn, 'q,w')
    bind(globalK, 'Control+k')
    bind(focusRich, 'Control+f')

    // The page key hint calls the exported SequenceTracker directly from its
    // own keydown listener, exactly like support/demo.js.
    const hint = new SequenceTracker()
    document.addEventListener('keydown', event => hint.registerKeypress(event))

    // ---- S1: unscoped global action still works from a non-input target ----
    let clickIndex = clicks.length
    event = key(document.body, 'j', {ctrlKey: true})
    check(clicksSince(clickIndex, 'global-j').length === 1 && event.defaultPrevented,
      'S1 global Control+J fires the unscoped document button and prevents default')
    assertRealPath(event, document.body, document.documentElement, 'S1')

    clickIndex = clicks.length
    event = key(document.body, 'k', {ctrlKey: true})
    check(clicksSince(clickIndex, 'global-k').length === 1 && event.defaultPrevented,
      'S1 non-input Control+K uses the last-registered unscoped candidate')

    // ---- S2: same-named editors only reach their own root's scoped button --
    const scopeCases = [
      {label: 'document editor', editor: docEditor, root: document, host: fixture, expected: 'doc-k', shadow: false},
      {label: 'shadow A editor', editor: aEditor, root: rootA, host: compA, expected: 'a-k', shadow: true},
      {label: 'nested shadow A2 editor', editor: a2Editor, root: rootA2, host: deepHost, expected: 'a2-k', shadow: true},
      {label: 'shadow B editor', editor: bEditor, root: rootB, host: compB, expected: 'b-k', shadow: true},
      {label: 'slotted light DOM editor', editor: lightEditor, root: document, host: compB, expected: 'light-k', shadow: false}
    ]
    for (const testCase of scopeCases) {
      testCase.editor.focus()
      check(testCase.root.activeElement === testCase.editor,
        'S2 ' + testCase.label + ' focus is the real input (' + testCase.expected + ')')
      const before = clicks.length
      event = key(testCase.editor, 'k', {ctrlKey: true})
      const newClicks = clicks.slice(before)
      check(newClicks.length === 1 && newClicks[0] === testCase.expected,
        'S2 ' + testCase.label + ' triggers only ' + testCase.expected + ' (got ' + newClicks.join(',') + ')')
      check(event.defaultPrevented, 'S2 ' + testCase.label + ' matching shortcut prevents default')
      const report = lastFireFor(testCase.expected)
      check(report && report.path.join('+') === 'Control+k' && report.cancelable,
        'S2 ' + testCase.label + ' hotkey-fire carries the full path and is cancelable')
      assertRealPath(event, testCase.editor, testCase.host, 'S2 ' + testCase.label, testCase.shadow)
    }

    // Explicit cross-component non-trigger checks for the duplicated contract.
    for (const [editor, forbidden] of [
      [docEditor, ['a-k', 'a2-k', 'b-k', 'light-k']],
      [aEditor, ['doc-k', 'a2-k', 'b-k', 'light-k']],
      [a2Editor, ['doc-k', 'a-k', 'b-k', 'light-k']],
      [bEditor, ['doc-k', 'a-k', 'a2-k', 'light-k']]
    ]) {
      const before = clicks.length
      key(editor, 'k', {ctrlKey: true})
      const leaked = clicks.slice(before).filter(id => forbidden.includes(id))
      check(leaked.length === 0, 'S2 no same-named button from another root responds (' + forbidden.join('/') + ')')
    }

    // ---- S3: contenteditable descendants are protected; scope is host id --
    const focusCalls = {count: 0}
    const originalFocus = focusRich.focus.bind(focusRich)
    focusRich.focus = function () {
      focusCalls.count += 1
      originalFocus()
    }
    const beforeFocus = clicks.length
    event = key(focusRichSpan, 'f', {ctrlKey: true})
    check(focusCalls.count === 1, 'S3 contenteditable candidate action calls focus() on the editable host')
    check(clicks.length === beforeFocus, 'S3 form-field candidate does not click()')
    check(event.defaultPrevented, 'S3 contenteditable host shortcut prevents default')
    check(lastFireFor('focus-rich') && lastFireFor('focus-rich').path.join('+') === 'Control+f',
      'S3 contenteditable shortcut reports its path')
    assertRealPath(event, focusRichSpan, document.body, 'S3 contenteditable span')

    const beforeRichK = clicks.length
    event = key(richSpan, 'k', {ctrlKey: true})
    check(clicks.slice(beforeRichK).join(',') === 'rich-k' && event.defaultPrevented,
      'S3 key on a span inside contenteditable uses the nearest explicit host id as scope')
    assertRealPath(event, richSpan, document.body, 'S3 rich span')

    hint.reset()
    const richGEvent = key(richSpan, 'g')
    event = key(richSpan, 'i')
    check(clicks.at(-1) === 'rich-gi' && lastFireFor('rich-gi').path.join(' ') === 'g i',
      'S3 sequence typed across contenteditable descendants fires the host-scoped sequence')
    check(!richGEvent.defaultPrevented && event.defaultPrevented,
      'S3 sequence prefix is not swallowed; the final matching key is prevented')
    check(hint.sequence === 'g i', 'S3 exported tracker accumulates one input owner sequence')

    // An editable host without an id has no scope to match: its keys must not
    // reach the unscoped global Control+K and must not be swallowed.
    const beforeNoid = clicks.length
    event = key(noidSpan, 'k', {ctrlKey: true})
    check(clicks.slice(beforeNoid).length === 0 && !event.defaultPrevented,
      'S3 id-less contenteditable matches no scope: no global action and key not swallowed')

    // ---- S4: nearest explicit contenteditable="false" island is non-input --
    const beforeIslandQ = clicks.length
    event = key(islandInner, 'q', {ctrlKey: true})
    check(clicks.slice(beforeIslandQ).length === 0 && !event.defaultPrevented,
      'S4 key inside the non-editable island does not reach the ancestor-scoped Rich2 shortcut')
    assertRealPath(event, islandInner, document.body, 'S4 island span')

    const beforeRich2Q = clicks.length
    event = key(rich2Text, 'q', {ctrlKey: true})
    check(clicks.slice(beforeRich2Q).join(',') === 'rich2-q' && event.defaultPrevented,
      'S4 key on the editable ancestor itself still uses the Rich2 scope')

    // The island is a non-input area, so it shares the original global sequence.
    const beforeIslandSeq = clicks.length
    key(islandInner, 'g')
    event = key(islandInner, 'h')
    check(clicks.slice(beforeIslandSeq).join(',') === 'global-seq' && event.defaultPrevented,
      'S4 non-editable island participates in the shared global g h sequence')
    check(lastFireFor('global-seq').path.join(' ') === 'g h', 'S4 global sequence detail.path is g h')

    // ---- S5: cross-input sequence must NOT merge (A g -> B i) --------------
    hint.reset()
    const beforeCross = clicks.length
    const gInA = key(aEditor, 'g')
    check(!gInA.defaultPrevented, 'S5 sequence prefix key is not prevented')
    check(hint.sequence === 'g' && hint.path.length === 1 && hint.path[0] === 'g',
      'S5 hint tracker records the first key owned by Shadow A editor')

    const iInB = key(bEditor, 'i')
    check(clicks.slice(beforeCross).length === 0,
      'S5 g in A then i in B completes no sequence (prefix belongs to different inputs/roots)')
    check(!iInB.defaultPrevented, 'S5 rejected cross-input final key is not prevented')
    check(hint.sequence === 'i' && hint.path.length === 1 && hint.path[0] === 'i',
      'S5 exported tracker drops the old prefix and keeps only the new input key (no caller reset)')

    // ---- S6: a fresh sequence completed inside the new input still works ---
    hint.reset()
    const beforeBSeq = clicks.length
    key(bEditor, 'g')
    event = key(bEditor, 'i')
    check(clicks.slice(beforeBSeq).join(',') === 'b-gi',
      'S6 fresh g i entirely inside Shadow B fires only B sequence button')
    check(lastFireFor('b-gi').path.join(' ') === 'g i' && event.defaultPrevented,
      'S6 Shadow B sequence reports full path and prevents the final key')
    check(hint.sequence === 'g i', 'S6 hint tracker continues a same-owner sequence')

    // Document component sequence still isolated from shadow sequences.
    const beforeDocSeq = clicks.length
    key(docEditor, 'g')
    event = key(docEditor, 'i')
    check(clicks.slice(beforeDocSeq).join(',') === 'doc-gi',
      'S6 document editor g i fires the document-scoped sequence only')
    check(lastFireFor('doc-gi').path.join(' ') === 'g i', 'S6 document sequence path is exact')

    // Slotted light DOM sequence (root is Document, scope is the light input).
    const beforeLightSeq = clicks.length
    key(lightEditor, 'g')
    event = key(lightEditor, 'i')
    check(clicks.slice(beforeLightSeq).join(',') === 'light-gi',
      'S6 slotted light-DOM editor sequence fires the Document-level slot button')

    // ---- S7: same input moved to a new root invalidates the old prefix -----
    hint.reset()
    mover.focus()
    check(rootA.activeElement === mover, 'S7 movable editor starts focused in Shadow A root')
    const beforeMove = clicks.length
    key(mover, 'g') // engine prefix owned by mover in rootA; the hint records it too
    check(hint.sequence === 'g' && hint.path.length === 1, 'S7 hint prefix belongs to the mover while in Shadow A')

    rootB.appendChild(mover) // same node, new physical root tree
    check(mover.getRootNode() === rootB, 'S7 mover now physically belongs to Shadow B root')
    const iAfterMove = key(mover, 'i')
    check(clicks.slice(beforeMove).length === 0,
      'S7 g in old root then i after cross-root move does not complete the old sequence')
    check(!iAfterMove.defaultPrevented, 'S7 cross-root rejected key is not prevented')
    check(hint.sequence === 'i' && hint.path.length === 1,
      'S7 tracker attributes the moved node to its new root and restarts with the current key')

    const beforeMovedFresh = clicks.length
    key(mover, 'g')
    event = key(mover, 'i')
    check(clicks.slice(beforeMovedFresh).join(',') === 'b-gi',
      'S7 a fresh g i after the move matches the new root\'s scoped B sequence button')
    check(event.defaultPrevented && lastFireFor('b-gi').path.join(' ') === 'g i',
      'S7 post-move sequence fires with full path and prevention')

    // ---- S8: comma aliases still work --------------------------------------
    clickIndex = clicks.length
    key(document.body, 'q')
    key(document.body, 'w')
    check(clicksSince(clickIndex, 'comma-btn').length === 2,
      'S8 comma-separated aliases q and w both trigger the same registered button')

    // ---- S9: uninstalling every binding leaves no triggerable action -------
    for (const element of installed) uninstall(element)
    const afterUninstall = clicks.length
    const replayTargets = [document.body, docEditor, aEditor, a2Editor, bEditor, lightEditor, richSpan, islandInner, mover]
    for (const target of replayTargets) {
      key(target, 'j', {ctrlKey: true})
      key(target, 'k', {ctrlKey: true})
      key(target, 'q', {ctrlKey: true})
      key(target, 'f', {ctrlKey: true})
      key(target, 'g')
      key(target, 'i')
      key(target, 'h')
      key(target, 'q')
      key(target, 'w')
    }
    check(clicks.length === afterUninstall,
      'S9 after uninstall all bindings, replayed keys (including shadow inputs) trigger no old actions')
    check(fireReports.length > 0, 'S9 hotkey-fire reports were captured while bindings were installed')

    lines.push('BASELINE PASS assertions=' + count)
    flush()
  } catch (error) {
    lines.push('FAIL ' + (error && error.stack ? error.stack : String(error)))
    flush()
  }
})()
