// Tests for CodeMirror.Doc's preserveLineSeparators mode.
//
// These groups exercise real Doc instances and, where selections or
// typed input are involved, an editor mounted on document.body. The
// expected values are computed from independent string-range references,
// never from the production serializer.

import { applyTextInput } from '../src/input/input.js'

// ---------------------------------------------------------------------------
// Independent reference implementation
// ---------------------------------------------------------------------------

// Split a string into logical lines and record the exact separator after
// every line (the final entry is always null). This mirrors the documented
// external contract, CRLF first, then CR or LF, with a trailing separator
// creating a final empty line.
function refSplit(str) {
  let lines = [], seps = [], pos = 0
  while (true) {
    let crlf = str.indexOf('\r\n', pos)
    let cr = str.indexOf('\r', pos)
    let lf = str.indexOf('\n', pos)
    let found = -1, sep = null
    if (crlf >= 0) {
      found = crlf; sep = '\r\n'
    } else if (cr >= 0 && cr < lf) {
      found = cr; sep = '\r'
    } else if (lf >= 0) {
      found = lf; sep = '\n'
    }
    if (found < 0) {
      lines.push(str.slice(pos))
      break
    }
    lines.push(str.slice(pos, found))
    seps.push(sep)
    pos = found + sep.length
  }
  return {lines, seps}
}

// Join lines using separators; missing separator entries use fallback.
function refJoin(lines, seps, fallback) {
  let out = lines.length ? lines[0] : ''
  for (let i = 1; i < lines.length; ++i)
    out += (seps && seps[i - 1] != null ? seps[i - 1] : fallback) + lines[i]
  return out
}

// A doc is described by {lines, seps}. Compute a range's serialization
// independently from the document state (not from getValue/getRange).
function refDocSplit(doc) {
  let n = doc.lineCount(), lines = []
  for (let i = 0; i < n; ++i) lines.push(doc.getLine(doc.firstLine() + i))
  return lines
}

// Serialize a slice of lines from `from` to `to` (positions) given a
// parallel array of separators (index i is the separator after line i).
function refSlice(lines, seps, firstLine, fromLine, fromCh, toLine, toCh, fallback) {
  let out = []
  for (let l = fromLine; l <= toLine; ++l) {
    let text = lines[l - firstLine]
    if (l === toLine) text = text.slice(0, toCh)
    if (l === fromLine) text = text.slice(fromCh)
    out.push(text)
  }
  let outSeps = []
  for (let l = fromLine; l < toLine; ++l) outSeps.push(seps[l - firstLine])
  return refJoin(out, outSeps, fallback)
}

// Apply a replacement to an independent (lines, seps) model. The inserted
// text has its own separators; if it is supplied as a plain line array,
// the default separator fills newly created boundaries. Boundaries outside
// the replaced range are never touched. `seps[i]` is the separator after
// line i (the final line has no separator).
function refApply(model, fromLine, fromCh, toLine, toCh, inserted, defaultSep) {
  let {lines, seps} = model
  let newLines = inserted.lines
  let newSeps = inserted.seps || []

  let prefix = lines[fromLine].slice(0, fromCh)
  let suffix = lines[toLine].slice(toCh)

  // Everything before the replaced range keeps its content and, for lines
  // strictly before fromLine, its separator.
  let outLines = lines.slice(0, fromLine)
  let outSeps = seps.slice(0, fromLine)

  // The replaced range is replaced by the inserted lines. The first
  // inserted line continues from the prefix; the last inserted line
  // continues into the suffix.
  let first = prefix + newLines[0]
  let last = newLines[newLines.length - 1] + suffix

  outLines.push(first)
  for (let i = 1; i < newLines.length; ++i) {
    // Boundary before inserted line i uses the inserted separator i-1,
    // or the default when the insertion carries no separator there.
    outSeps.push(newSeps[i - 1] != null ? newSeps[i - 1] : defaultSep)
    outLines.push(i === newLines.length - 1 ? last : newLines[i])
  }

  // If nothing was inserted on multiple lines (newLines.length == 1),
  // outLines already contains first+last merged below.
  if (newLines.length === 1) outLines[outLines.length - 1] = first + suffix

  // The boundary after the final inserted/replaced line is the separator
  // that followed the last replaced original line (if that line was not
  // the document's final line). Everything after keeps its separators.
  if (toLine < lines.length - 1) {
    outSeps.push(seps[toLine])
    for (let l = toLine + 1; l < lines.length; ++l) {
      outLines.push(lines[l])
      if (l < lines.length - 1) outSeps.push(seps[l])
    }
  }
  return {lines: outLines, seps: outSeps}
}

function modelOf(str) {
  let spl = refSplit(str)
  return {lines: spl.lines, seps: spl.seps.slice(0, -1)}
}

function serializeModel(model, fallback) {
  return refJoin(model.lines, model.seps, fallback)
}

function sameModel(model, doc, fallback) {
  let lines = refDocSplit(doc)
  let expected = serializeModel(model, fallback)
  return doc.getValue() === expected && JSON.stringify(lines) === JSON.stringify(model.lines)
}

// ---------------------------------------------------------------------------
// serialization
// ---------------------------------------------------------------------------

export async function serialization({CodeMirror, check}) {
  const raw = 'A\r\nB\rC\nD'
  const doc = new CodeMirror.Doc(raw, null, 0, null, null, {preserveLineSeparators: true})
  const model = modelOf(raw)

  check(doc.getValue() === raw, 'constructor round-trips mixed separators')
  check(JSON.stringify(doc.getValue(false)) === JSON.stringify(['A', 'B', 'C', 'D']),
        'logical lines split CRLF, CR, LF')
  check(doc.getValue('\r\n') === 'A\r\nB\r\nC\r\nD', 'explicit separator forces unification')
  doc.setSelection({line: 0, ch: 0}, {line: 3, ch: 1})
  check(JSON.stringify(doc.getSelections()) === JSON.stringify([raw]),
        'getSelections with no separator keeps real boundaries')

  // The third line's first character index (CRLF counts two code units).
  check(doc.indexFromPos({line: 2, ch: 0}) === 5, 'index of third line start is 5')
  check(doc.getRange({line: 0, ch: 1}, {line: 2, ch: 0}) ===
        refSlice(model.lines, model.seps, 0, 0, 1, 2, 0, '\n'),
        'getRange keeps original separators instead of two LFs: ' +
        JSON.stringify(doc.getRange({line: 0, ch: 1}, {line: 2, ch: 0})))
  check(doc.getRange({line: 0, ch: 1}, {line: 2, ch: 0}, '\n') === '\nB\n',
        'getRange with explicit separator still normalizes')

  // CRLF middle offset maps to end of previous line; next line starts two
  // code units later.
  check(JSON.stringify(doc.posFromIndex(2), rejectSticky) === JSON.stringify({line: 0, ch: 1}),
        'offset inside CRLF maps to previous line end')
  check(JSON.stringify(doc.posFromIndex(3), rejectSticky) === JSON.stringify({line: 1, ch: 0}),
        'line after CRLF starts two units later')
  check(JSON.stringify(doc.posFromIndex(4), rejectSticky) === JSON.stringify({line: 1, ch: 1}),
        'offset at the solo CR maps to previous line end')
  check(JSON.stringify(doc.posFromIndex(5), rejectSticky) === JSON.stringify({line: 2, ch: 0}),
        'solo CR boundary advances one unit')

  // All legal logical positions round-trip through indexFromPos/posFromIndex.
  for (let line = doc.firstLine(); line <= doc.lastLine(); ++line) {
    for (let ch = 0; ch <= doc.getLine(line).length; ++ch) {
      let idx = doc.indexFromPos({line, ch})
      let back = doc.posFromIndex(idx)
      check(back.line === line && back.ch === ch,
            'round trip ' + JSON.stringify({line, ch}) + ' via index ' + idx)
    }
  }

  // First-line numbering: the doc serializes from its own origin.
  const offset = new CodeMirror.Doc(raw, null, 5, null, null, {preserveLineSeparators: true})
  check(offset.firstLine() === 5, 'first line number honoured')
  check(offset.indexFromPos({line: 5, ch: 0}) === 0, 'offset doc starts at index 0')
  check(offset.indexFromPos({line: 7, ch: 0}) === 5, 'offset doc third line at index 5')
  check(offset.getRange({line: 5, ch: 1}, {line: 7, ch: 0}) === '\r\nB\r',
        'offset getRange keeps separators')

  // Empty lines, trailing separators and explicit lineSep fallback.
  const trailing = new CodeMirror.Doc('A\r\n', null, 0, null, null, {preserveLineSeparators: true})
  check(JSON.stringify(trailing.getValue(false)) === JSON.stringify(['A', '']),
        'trailing separator creates a final empty line')
  check(trailing.getValue() === 'A\r\n', 'trailing separator preserved')
  check(trailing.indexFromPos({line: 1, ch: 0}) === 3, 'trailing empty line index')

  const blanks = new CodeMirror.Doc('\r\n\r\n\n', null, 0, null, null, {preserveLineSeparators: true})
  check(JSON.stringify(blanks.getValue(false)) === JSON.stringify(['', '', '', '']),
        'consecutive separators give empty lines')
  check(blanks.getValue() === '\r\n\r\n\n', 'consecutive separators preserved')

  const fallback = new CodeMirror.Doc('A\r\nB', null, 0, '\r\n', null, {preserveLineSeparators: true})
  check(fallback.getValue() === 'A\r\nB', 'lineSep used only as default, source wins')

  // Legacy (no preserve) behavior is unchanged.
  const plain = new CodeMirror.Doc(raw)
  check(plain.getValue() === 'A\nB\nC\nD', 'plain Doc still normalizes to LF')
  check(plain.getRange({line: 0, ch: 1}, {line: 2, ch: 0}) === '\nB\n',
        'plain Doc range still normalized')
  check(plain.indexFromPos({line: 2, ch: 0}) === 4, 'plain Doc uses fixed separator size')

  // Explicit separator arguments on a preserving doc.
  check(doc.getValue(false).length === 4, 'getValue(false) still an array')
  check(doc.getValue('') === 'A\nB\nC\nD', 'empty separator falls back to the original rule')
  check(doc.getSelections('-')[0] === 'A-B-C-D', 'explicit separator overrides')
  check(doc.getSelection() === raw, 'getSelection with no separator uses real boundaries')
}

function rejectSticky(key, value) { return key === 'sticky' ? undefined : value }

// ---------------------------------------------------------------------------
// edits
// ---------------------------------------------------------------------------

export async function edits({CodeMirror, check}) {
  const defaultSep = '\n'
  const doc = new CodeMirror.Doc('A\r\nB\rC\nD', null, 0, null, null, {preserveLineSeparators: true})
  let model = modelOf('A\r\nB\rC\nD')

  // Several mixed edits; each verified against the independent model.
  doc.replaceRange('x\r\ny', {line: 1, ch: 0}, {line: 1, ch: 1})
  model = refApply(model, 1, 0, 1, 1, refSplit('x\r\ny'), defaultSep)
  check(sameModel(model, doc, defaultSep),
        'inserted CRLF survives the edit: ' + JSON.stringify(doc.getValue()) + ' expected ' + JSON.stringify(serializeModel(model, defaultSep)))

  doc.replaceRange('', {line: 1, ch: 1}, {line: 2, ch: 1})
  model = refApply(model, 1, 1, 2, 1, refSplit(''), defaultSep)
  check(sameModel(model, doc, defaultSep),
        'cross-line deletion removes only the range boundaries')

  doc.replaceRange('p\rq\nr', {line: 0, ch: 1}, {line: 1, ch: 0})
  model = refApply(model, 0, 1, 1, 0, refSplit('p\rq\nr'), defaultSep)
  check(sameModel(model, doc, defaultSep),
        'three-way mixed insertion keeps outside boundaries')

  // Whole-line replacement: replace line 0 entirely, keeping outside
  // boundaries.
  doc.replaceRange('', {line: 0, ch: 0}, {line: 0, ch: doc.getLine(0).length})
  model = refApply(model, 0, 0, 0, model.lines[0].length, refSplit(''), defaultSep)
  check(sameModel(model, doc, defaultSep),
        'whole-line replacement collapses to an empty line')

  // Whole-line replacement can also insert several lines while the
  // boundaries before and after the replaced line stay as they were.
  const whole = new CodeMirror.Doc('A\r\nB\r\nC', null, 0, null, null, {preserveLineSeparators: true})
  whole.replaceRange('p\r\nq', {line: 1, ch: 0}, {line: 1, ch: 1})
  check(whole.getValue() === 'A\r\np\r\nq\r\nC',
        'whole-line multi-line replacement keeps surrounding boundaries: ' + JSON.stringify(whole.getValue()))
  whole.undo()
  check(whole.getValue() === 'A\r\nB\r\nC', 'whole-line replacement undo restores boundaries')

  // Deleting whole lines removes only their boundaries.
  const delLines = new CodeMirror.Doc('A\r\nB\r\nC\r\nD', null, 0, null, null, {preserveLineSeparators: true})
  delLines.replaceRange('', {line: 1, ch: 0}, {line: 3, ch: 0})
  check(delLines.getValue() === 'A\r\nD', 'deleting whole lines removes their boundaries: ' + JSON.stringify(delLines.getValue()))
  delLines.undo()
  check(delLines.getValue() === 'A\r\nB\r\nC\r\nD', 'deleting whole lines undone')

  // String-form setValue preserves the argument's own separators.
  doc.setValue('one\r\ntwo\rthree\nfour')
  check(doc.getValue() === 'one\r\ntwo\rthree\nfour',
        'setValue preserves its own mixed separators')

  // replaceSelection and replaceSelections keep the inserted boundaries.
  doc.setSelection({line: 0, ch: 1}, {line: 1, ch: 0})
  doc.replaceSelection('1\r\n2')
  check(doc.getValue() === 'o1\r\n2two\rthree\nfour',
        'replaceSelection keeps inserted separators: ' + JSON.stringify(doc.getValue()))

  doc.setSelections([
    {anchor: {line: 0, ch: 4}, head: {line: 0, ch: 4}},
    {anchor: {line: 2, ch: 0}, head: {line: 2, ch: 0}}
  ])
  doc.replaceSelections(['\nA', '\rB'], null, '+input')
  // The later selection is applied first (descending), so the first
  // replacement's positions stay valid. Apply both independently in
  // descending order from the pre-edit model.
  let base = modelOf('o1\r\n2two\rthree\nfour')
  let afterSecond = refApply(base, 2, 0, 2, 0, refSplit('\rB'), defaultSep)
  let afterFirst = refApply(afterSecond, 0, 4, 0, 4, refSplit('\nA'), defaultSep)
  check(doc.getValue() === serializeModel(afterFirst, defaultSep),
        'multi-selection replacement keeps per-segment separators: got ' +
        JSON.stringify(doc.getValue()) + ' want ' + JSON.stringify(serializeModel(afterFirst, defaultSep)))

  // Pasting through the real input path keeps the pasted separators and
  // can be undone/redone.
  const pdoc = new CodeMirror.Doc('A\r\nB\rC\nD', null, 0, null, null, {preserveLineSeparators: true})
  const cm = CodeMirror(document.body, {value: pdoc})
  cm.setSelection({line: 1, ch: 0}, {line: 1, ch: 1})
  cm.clearHistory()
  cm.operation(() => applyTextInput(cm, 'P\r\nQ\rR', 0, null, '+input'))
  check(cm.getValue() === 'A\r\nP\r\nQ\rR\rC\nD',
        'pasted mixed separators survive real input')
  cm.undo()
  check(cm.getValue() === 'A\r\nB\rC\nD', 'undo restores pasted-over separators')
  cm.redo()
  check(cm.getValue() === 'A\r\nP\r\nQ\rR\rC\nD', 'redo restores pasted separators')
  cm.getWrapperElement().remove()

  // Cancelled beforeChange: text, separators and history untouched.
  const cancelDoc = new CodeMirror.Doc('A\r\nB', null, 0, null, null, {preserveLineSeparators: true})
  let cancelOnce = true
  const canceller = (d, change) => { if (cancelOnce) { cancelOnce = false; change.cancel() } }
  cancelDoc.on('beforeChange', canceller)
  let gen = cancelDoc.changeGeneration()
  cancelDoc.replaceRange('z\r', {line: 0, ch: 0}, {line: 1, ch: 1})
  check(cancelDoc.getValue() === 'A\r\nB', 'cancelled edit leaves text unchanged')
  check(cancelDoc.isClean(gen), 'cancelled edit leaves generation unchanged')
  check(cancelDoc.history.done.filter(e => e.changes).length === 0,
        'cancelled edit leaves no history')
  cancelDoc.off('beforeChange', canceller)

  // Rewritten text array in beforeChange: new boundaries default, outside
  // boundaries kept.
  const rewrite = new CodeMirror.Doc('A\r\nB\r\nC', null, 0, null, null, {preserveLineSeparators: true})
  const rewriteHandler = (d, change) => { change.update(null, null, ['p', 'q']) }
  rewrite.on('beforeChange', rewriteHandler)
  rewrite.replaceRange('#', {line: 1, ch: 0}, {line: 1, ch: 1})
  check(rewrite.getValue() === 'A\r\np\nq\r\nC',
        'rewritten array boundaries use the default separator, outside kept')
  rewrite.off('beforeChange', rewriteHandler)

  // A separator-only swap is a real change: change event, generation and
  // undo all observe it even though getValue(false) is identical.
  const sepDoc = new CodeMirror.Doc('A\r\nB', null, 0, null, null, {preserveLineSeparators: true})
  const sepCm = CodeMirror(document.body, {value: sepDoc})
  let seen = 0
  sepCm.on('change', () => ++seen)
  gen = sepCm.changeGeneration()
  sepCm.replaceRange('\r', {line: 0, ch: 1}, {line: 1, ch: 0})
  check(JSON.stringify(sepCm.getValue(false)) === JSON.stringify(['A', 'B']),
        'separator-only edit leaves logical lines identical')
  check(sepCm.getValue() === 'A\rB', 'separator-only edit changes the boundary')
  check(seen === 1, 'separator-only edit fires change')
  check(!sepCm.isClean(gen), 'separator-only edit bumps the generation')
  check(sepCm.doc.history.done.filter(e => e.changes).length === 1,
        'separator-only edit enters history')
  sepCm.undo()
  check(sepCm.getValue() === 'A\r\nB', 'separator-only edit undone')
  sepCm.redo()
  check(sepCm.getValue() === 'A\rB', 'separator-only edit redone')
  sepCm.getWrapperElement().remove()
}

// ---------------------------------------------------------------------------
// history
// ---------------------------------------------------------------------------

export async function history({CodeMirror, check}) {
  const doc = new CodeMirror.Doc('A\r\nB\rC\nD', null, 0, null, null, {preserveLineSeparators: true})
  doc.replaceRange('Q\r\nW', {line: 1, ch: 0}, {line: 1, ch: 1}, 'one')
  doc.replaceRange('\rX', {line: 3, ch: 0}, {line: 3, ch: 1}, 'two')
  const edited = doc.getValue()

  // Every step undone then redone through the live document.
  doc.undo()
  check(doc.getValue() === 'A\r\nQ\r\nW\rC\nD', 'first undo keeps its own separators: ' + JSON.stringify(doc.getValue()))
  doc.undo()
  check(doc.getValue() === 'A\r\nB\rC\nD', 'second undo returns to the original separators')
  doc.redo()
  check(doc.getValue() === 'A\r\nQ\r\nW\rC\nD', 'first redo restores separators')
  doc.redo()
  check(doc.getValue() === edited, 'second redo restores the edited text')

  // History JSON round-trips separator history. While a step is undone,
  // the reverse event in `done`/`undone` carries the exact separators
  // that redo will need, so examine that state.
  doc.undo(); doc.undo()
  const json = JSON.parse(JSON.stringify(doc.getHistory()))
  let seenSeps = false
  for (const ev of json.done.concat(json.undone))
    if (ev.changes) for (const c of ev.changes)
      if (c.textSeps && c.textSeps.length) seenSeps = true
  check(seenSeps, 'history JSON carries separator arrays')
  check(doc.getValue() === 'A\r\nB\rC\nD', 'fully undone before JSON restore')

  // Restoring that JSON into a fresh doc reproduces both directions.
  const clone = new CodeMirror.Doc(doc.getValue(), null, 0, null, null, {preserveLineSeparators: true})
  clone.setHistory(json)
  clone.redo(); clone.redo()
  check(clone.getValue() === edited, 'history JSON redo restores separators: ' + JSON.stringify(clone.getValue()))
  clone.undo(); clone.undo()
  check(clone.getValue() === 'A\r\nB\rC\nD', 'history JSON undo restores separators: ' + JSON.stringify(clone.getValue()))

  // getHistory output is a deep, independent snapshot.
  const live = doc.getHistory()
  live.done.length = 0
  check(doc.history.done.length > 0, 'getHistory returns independent arrays')

  // Direction and grouping survive.
  doc.setDirection('rtl')
  doc.clearHistory()
  const before = doc.getValue()
  // Two edits with distinct, non-merging origins produce two undo events.
  doc.replaceRange('a\r\nb', {line: 0, ch: 0}, {line: 0, ch: 0}, 'first')
  const afterFirst = doc.getValue()
  doc.replaceRange('c', {line: 2, ch: 0}, {line: 2, ch: 0}, 'second')
  doc.undo()
  check(doc.getValue() === afterFirst, 'first undo removes only the second change: ' +
        JSON.stringify(doc.getValue()) + ' want ' + JSON.stringify(afterFirst))
  doc.undo()
  check(doc.getValue() === before, 'second undo removes the insertion')
  doc.redo()
  check(doc.direction === 'rtl', 'direction preserved across undo/redo')
  check(doc.getValue() === afterFirst, 'redo restores the first insertion with separators')
}

// ---------------------------------------------------------------------------
// linked
// ---------------------------------------------------------------------------

export async function linked({CodeMirror, check}) {
  const parent = new CodeMirror.Doc('A\r\nB\rC\nD', null, 0, null, null, {preserveLineSeparators: true})
  const child = parent.linkedDoc({from: 1, to: 3, sharedHist: true})

  check(child.firstLine() === 1, 'child keeps the parent numbering')
  check(child.getValue() === 'B\rC', 'child exports only its own range')
  check(child.getLineHandle(child.lastLine()).sepAfter === null,
        'the separator after the child last line is not exported')
  check(child.preserveLineSeparators === true, 'child inherits the mode')

  // Edit in the child propagates to the parent with the true separators.
  child.replaceRange('x\r\ny', {line: 1, ch: 1}, {line: 1, ch: 1})
  check(child.getValue() === 'Bx\r\ny\rC', 'child edit keeps its separators: ' + JSON.stringify(child.getValue()))
  check(parent.getValue() === 'A\r\nBx\r\ny\rC\nD',
        'parent receives the child edit with the same separators: ' + JSON.stringify(parent.getValue()))

  // Edit in the parent propagates back, and the child range is shifted.
  parent.setSelection({line: 0, ch: 0})
  parent.replaceRange('P\r\nQ\r\n', {line: 0, ch: 0}, {line: 0, ch: 0})
  check(parent.getValue() === 'P\r\nQ\r\nA\r\nBx\r\ny\rC\nD',
        'parent edit above child: ' + JSON.stringify(parent.getValue()))
  check(child.getValue() === 'Bx\r\ny\rC', 'child text unchanged')
  check(child.firstLine() === 3, 'child range shifted by two lines')

  // Undo through the shared history on both sides.
  parent.undo()
  check(parent.getValue() === 'A\r\nBx\r\ny\rC\nD',
        'parent undo removes inserted lines: ' + JSON.stringify(parent.getValue()))
  check(child.getValue() === 'Bx\r\ny\rC', 'child follows parent undo')
  check(child.firstLine() === 1, 'child range shifted back')
  child.undo()
  check(parent.getValue() === 'A\r\nB\rC\nD',
        'child undo reaches the shared history: ' + JSON.stringify(parent.getValue()))
  check(child.getValue() === 'B\rC', 'child restored to its own separators')

  // Unlink: each continues independently.
  parent.unlinkDoc(child)
  child.replaceRange('\r', {line: 1, ch: 1}, {line: 2, ch: 0})
  check(child.getValue() === 'B\rC', 'child edits after unlink keep own separators')
  check(parent.getValue() === 'A\r\nB\rC\nD', 'parent is untouched after unlink')
  parent.replaceRange('Z\n', {line: 0, ch: 0}, {line: 0, ch: 0})
  check(parent.getValue() === 'Z\nA\r\nB\rC\nD', 'parent edits after unlink use own separators')
  check(child.getValue() === 'B\rC', 'child is untouched by the parent after unlink')

  // Two-way edits within a shifted linked range.
  const p2 = new CodeMirror.Doc('A\nB\r\nC\rD', null, 0, null, null, {preserveLineSeparators: true})
  const c2 = p2.linkedDoc({from: 2, to: 4, sharedHist: true})
  check(c2.getValue() === 'C\rD', 'second child initial range')
  p2.replaceRange('NEW\r\n', {line: 0, ch: 0}, {line: 0, ch: 0})
  check(c2.getValue() === 'C\rD', 'shifted child range still correct')
  check(c2.firstLine() === 3, 'shifted first line number')
  c2.replaceRange('m\r\nn', {line: 3, ch: 0}, {line: 3, ch: 0})
  check(p2.getValue() === 'NEW\r\nA\nB\r\nm\r\nnC\rD', 'parent sees shifted child edit')
  p2.undo()
  check(p2.getValue() === 'NEW\r\nA\nB\r\nC\rD', 'undo of child edit through parent')
  p2.undo()
  check(p2.getValue() === 'A\nB\r\nC\rD', 'undo of parent insertion')

  // sharedHist=false: edits propagate but histories are independent.
  const p3 = new CodeMirror.Doc('A\r\nB\r\nC', null, 0, null, null, {preserveLineSeparators: true})
  const c3 = p3.linkedDoc({from: 1, to: 3})
  c3.replaceRange('X\rY', {line: 1, ch: 1}, {line: 2, ch: 0})
  check(p3.getValue() === 'A\r\nBX\rYC',
        'edit propagates across unshared history: ' + JSON.stringify(p3.getValue()))
  check(c3.getValue() === 'BX\rYC', 'child own view: ' + JSON.stringify(c3.getValue()))
  check(p3.history !== c3.history, 'unshared histories are distinct objects')
  // The parent's history is rebased (the overlapping change is discarded),
  // so it does not expose the child's edit for undo; the child's own
  // history does.
  c3.undo()
  check(p3.getValue() === 'A\r\nB\r\nC', 'child undo reverts the edit in both views: ' + JSON.stringify(p3.getValue()))
  check(c3.getValue() === 'B\r\nC', 'child own view after its own undo: ' + JSON.stringify(c3.getValue()))
  // Parent edits still flow to the child while linked.
  p3.replaceRange('\r\nZ', {line: 0, ch: 0}, {line: 0, ch: 0})
  check(c3.getValue() === 'B\r\nC', 'child text unaffected by an edit above its range')
  check(p3.getValue() === '\r\nZA\r\nB\r\nC', 'parent edit uses its own separators')
}
