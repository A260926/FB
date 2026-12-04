import {describe, test} from 'node:test'
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {fileURLToPath} from 'node:url'
import path from 'node:path'

// The extensionless imports below are resolved by the loader provided with the
// task environment:
//   node --loader ./.baseline-support/resolve.mjs --test core/test/grapheme-input.mjs
import {maskInput} from '../../vanilla/src/vanillaTextMask'
import createTextMaskInputElement from '../src/createTextMaskInputElement'
import conformToMask from '../src/conformToMask'
import adjustCaretPosition from '../src/adjustCaretPosition'
import {
  utf16OffsetToClusterPosition,
  clusterPositionToUtf16Offset,
  validateGraphemeMask
} from '../src/grapheme'

// ---------------------------------------------------------------------------
// Grapheme helpers (the same platform API the implementation uses).
// ---------------------------------------------------------------------------
const segmenter = new Intl.Segmenter(undefined, {granularity: 'grapheme'})

function graphemes(value) {
  return Array.from(segmenter.segment(value), (segment) => segment.segment)
}

function clusterBoundaries(value) {
  return Array.from(segmenter.segment(value), (segment) => ({
    start: segment.index,
    end: segment.index + segment.segment.length
  }))
}

function isClusterBoundary(value, offset) {
  if (offset === 0 || offset === value.length) {
    return true
  }

  return clusterBoundaries(value).some((boundary) => (
    offset === boundary.start || offset === boundary.end
  ))
}

// A slot regex that accepts any single non-empty extended grapheme cluster.
// The implementation calls `regex.test(cluster)` with the *whole* cluster string,
// so `/./u` sees the first Unicode code point of every non-empty cluster.
const ANY_CLUSTER = /./u

// The mask from the task: three arbitrary non-empty cluster slots separated by
// short hyphen literals. Every mask element is exactly one grapheme cluster.
const THREE_CLUSTER_MASK = [ANY_CLUSTER, '-', ANY_CLUSTER, '-', ANY_CLUSTER]

// é (U+00E9, one UTF-16 unit) + woman technologist ZWJ sequence (7 UTF-16
// units) + China flag regional-indicator pair (4 UTF-16 units) = 12 UTF-16
// units but only 3 extended grapheme clusters.
const PASTE_SAMPLE = 'é👩🏽‍💻🇨🇳'
const PASTE_SAMPLE_UTF16_LENGTH = 12
const PASTE_CONFORMED = 'é-👩🏽‍💻-🇨🇳'
const PASTE_CONFORMED_UTF16_LENGTH = 14

// ---------------------------------------------------------------------------
// Minimal DOM input harness. It implements just enough of the HTMLInputElement
// surface that the real vanilla binding and core controller use: `value`,
// `selectionStart/End`, `setSelectionRange` and the input event listener map.
// Selection offsets are plain UTF-16 offsets and are NOT clamped, so tests can
// deliberately place an endpoint inside a cluster.
// ---------------------------------------------------------------------------
function createFakeInput(initialValue = '') {
  const listeners = new Map()
  const input = {
    value: initialValue,
    selectionStart: initialValue.length,
    selectionEnd: initialValue.length,

    setSelectionRange(start, end) {
      this.selectionStart = start
      this.selectionEnd = (end === undefined) ? start : end
    },

    addEventListener(type, handler) {
      listeners.set(type, handler)
    },

    removeEventListener(type, handler) {
      if (listeners.get(type) === handler) {
        listeners.delete(type)
      }
    }
  }

  return {
    input,
    listeners,

    // Emulates the browser delivering an `input` event after the edit mutated
    // the value and selection. The vanilla handler reads `event.target.value`
    // and the controller reads `inputElement.selectionEnd`.
    fireInput(nextValue, selectionStart, selectionEnd) {
      input.value = nextValue
      input.selectionStart = (selectionStart === undefined) ? nextValue.length : selectionStart
      input.selectionEnd = (selectionEnd === undefined) ? input.selectionStart : selectionEnd
      listeners.get('input')({target: input})
    }
  }
}

function focusInput(input) {
  globalThis.document = {activeElement: input}
}

function makeGraphemeBinding(options = {}) {
  const harness = createFakeInput(options.initialValue ?? '')
  focusInput(harness.input)

  const binding = maskInput({
    inputElement: harness.input,
    mask: THREE_CLUSTER_MASK,
    characterMode: 'grapheme',
    ...options
  })

  return {...harness, binding}
}

describe('characterMode: grapheme — paste through the vanilla event entry', () => {
  test('pastes three clusters and renders them in three dash-separated slots with a UTF-16 caret', () => {
    const {input, listeners, fireInput, binding} = makeGraphemeBinding()

    assert.equal(input.value, '') // showMask defaults to false
    assert.equal(binding.textMaskInputElement.state.previousConformedValue, '')

    // Simulate a paste of the raw cluster sequence at the end of the field.
    fireInput(PASTE_SAMPLE, PASTE_SAMPLE_UTF16_LENGTH, PASTE_SAMPLE_UTF16_LENGTH)

    // DOM text is the fully masked value; clusters are never split or normalized.
    assert.equal(input.value, PASTE_CONFORMED)
    assert.deepEqual(graphemes(input.value), ['é', '-', '👩🏽‍💻', '-', '🇨🇳'])
    assert.equal(input.value.length, PASTE_CONFORMED_UTF16_LENGTH)

    // DOM selection coordinates stay UTF-16 offsets (14 = end of the masked
    // string), and the caret sits on a cluster boundary.
    assert.equal(input.selectionStart, PASTE_CONFORMED_UTF16_LENGTH)
    assert.equal(input.selectionEnd, PASTE_CONFORMED_UTF16_LENGTH)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))

    // The core input state used by the controller is updated for the next edit.
    assert.equal(binding.textMaskInputElement.state.previousConformedValue, PASTE_CONFORMED)
    assert.equal(binding.textMaskInputElement.state.previousPlaceholder, '_-_-_')

    binding.destroy()
    assert.equal(listeners.size, 0)
  })

  test('drives two consecutive edits (inner selection replacement then whole-cluster deletion) and tracks state', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    const binding = maskInput({
      inputElement: input,
      mask: THREE_CLUSTER_MASK,
      characterMode: 'grapheme'
    })
    const state = binding.textMaskInputElement.state

    // Edit 1: paste.
    harness.fireInput(PASTE_SAMPLE, 12, 12)
    assert.equal(input.value, PASTE_CONFORMED)
    assert.equal(input.selectionEnd, 14)
    assert.equal(state.previousConformedValue, PASTE_CONFORMED)

    // Edit 2: the user selects the middle data cluster `👩🏽‍💻` (UTF-16 range
    // [2, 9) inside the rendered value) and types `😀`. The browser replaces the
    // selection with the new cluster and places the caret right after it, at
    // UTF-16 offset 4 (`é-😀` is 1+1+2 code units).
    harness.fireInput('é-😀-🇨🇳', 4, 4)

    assert.equal(input.value, 'é-😀-🇨🇳')
    assert.deepEqual(graphemes(input.value), ['é', '-', '😀', '-', '🇨🇳'])
    assert.equal(input.selectionStart, 4)
    assert.equal(input.selectionEnd, 4)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))
    assert.equal(state.previousConformedValue, 'é-😀-🇨🇳')

    // Edit 3: Backspace with the caret after the replaced middle cluster removes
    // the entire `😀` cluster (the two surrounding hyphens become adjacent in
    // the post-edit DOM value). With the default keepCharPositions=false the
    // established Text Mask reflow semantics move the remaining flag cluster
    // into the middle slot and leave the last slot as a guide placeholder; the
    // deleted cluster itself is gone atomically and the caret is safe.
    harness.fireInput('é--🇨🇳', 2, 2)

    assert.equal(input.value, 'é-🇨🇳-_')
    assert.deepEqual(graphemes(input.value), ['é', '-', '🇨🇳', '-', '_'])
    assert.ok(!input.value.includes('😀'))
    assert.equal(input.selectionEnd, 1)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))
    assert.equal(state.previousConformedValue, 'é-🇨🇳-_')

    binding.destroy()
    assert.equal(harness.listeners.size, 0)
  })

  test('inserts a cluster into a guided empty slot through the vanilla event entry', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    const binding = maskInput({
      inputElement: input,
      mask: THREE_CLUSTER_MASK,
      characterMode: 'grapheme'
    })

    // Two clusters fill the first two slots; the third stays a guide `_`.
    harness.fireInput('é👩🏽‍💻', 8, 8) // é(1) + ZWJ sequence(7) = 8 UTF-16 units
    assert.equal(input.value, 'é-👩🏽‍💻-_')
    assert.equal(input.selectionEnd, 10) // boundary before the final `_`

    // Type `🎉` (a surrogate-pair cluster) at the last slot. The browser inserts
    // it before the guide placeholder and places the caret after it (UTF-16 12).
    harness.fireInput('é-👩🏽‍💻-🎉_', 12, 12)

    assert.equal(input.value, 'é-👩🏽‍💻-🎉')
    assert.deepEqual(graphemes(input.value), ['é', '-', '👩🏽‍💻', '-', '🎉'])
    assert.equal(input.selectionStart, 12)
    assert.equal(input.selectionEnd, 12)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))
    assert.equal(binding.textMaskInputElement.state.previousConformedValue, 'é-👩🏽‍💻-🎉')

    binding.destroy()
  })
})

describe('characterMode: grapheme — cluster-atomic deletion and separator edits', () => {
  test('Backspace at the end deletes the whole flag cluster, never its surrogate halves', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    const binding = maskInput({inputElement: input, mask: THREE_CLUSTER_MASK, characterMode: 'grapheme'})

    harness.fireInput(PASTE_SAMPLE, 12, 12)
    assert.equal(input.value, PASTE_CONFORMED)

    // Caret at the end of the rendered value (offset 14); Backspace removes the
    // last cluster `🇨🇳` occupying UTF-16 [10, 14). The post-edit DOM value keeps
    // the trailing separator and the caret is at offset 10.
    harness.fireInput('é-👩🏽‍💻-', 10, 10)

    assert.equal(input.value, 'é-👩🏽‍💻-_')
    // The ZWJ/s Skin-tone sequence survives intact and is not split or rebuilt.
    assert.ok(input.value.includes('👩🏽‍💻'))
    assert.deepEqual(graphemes(input.value), ['é', '-', '👩🏽‍💻', '-', '_'])
    assert.equal(input.selectionEnd, 9) // boundary immediately before the re-added trailing '-'
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))

    binding.destroy()
  })

  test('deleting only a separator literal is restored without dropping adjacent clusters', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    maskInput({inputElement: input, mask: THREE_CLUSTER_MASK, characterMode: 'grapheme'})

    harness.fireInput(PASTE_SAMPLE, 12, 12)

    // The first hyphen (UTF-16 index 1 in the rendered value) is deleted. The
    // post-edit value has the adjacent clusters directly next to each other and
    // the caret at offset 1.
    harness.fireInput('é👩🏽‍💻-🇨🇳', 1, 1)

    // The mask re-inserts the separator and keeps both neighbouring data clusters.
    assert.equal(input.value, PASTE_CONFORMED)
    assert.deepEqual(graphemes(input.value), ['é', '-', '👩🏽‍💻', '-', '🇨🇳'])
    assert.equal(input.selectionEnd, 1)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))
  })

  test('UTF-16 caret offsets inside a cluster map to the containing cluster and back to boundaries', () => {
    const rendered = PASTE_CONFORMED // middle ZWJ cluster occupies [2, 9)

    // Offset 4 is strictly inside `👩🏽‍💻` (between code units of the sequence).
    assert.deepEqual(utf16OffsetToClusterPosition(rendered, 4), {position: 2, containing: 2})
    // Boundary offsets map to the matching cluster position.
    assert.deepEqual(utf16OffsetToClusterPosition(rendered, 2), {position: 2, containing: -1})
    assert.deepEqual(utf16OffsetToClusterPosition(rendered, 9), {position: 3, containing: -1})
    assert.deepEqual(utf16OffsetToClusterPosition(rendered, 14), {position: 5, containing: -1})

    // Cluster coordinates map back to UTF-16 offsets that are always boundaries.
    assert.equal(clusterPositionToUtf16Offset(rendered, 2), 2)
    assert.equal(clusterPositionToUtf16Offset(rendered, 3), 9)
    assert.equal(clusterPositionToUtf16Offset(rendered, 5), 14)
    assert.ok(isClusterBoundary(rendered, clusterPositionToUtf16Offset(rendered, 2)))
  })

  test('adjustCaretPosition in grapheme mode returns a UTF-16 cluster boundary for interior carets', () => {
    const conformedValue = 'é-_-🇨🇳'
    const caret = adjustCaretPosition({
      characterMode: 'grapheme',
      previousConformedValue: PASTE_CONFORMED,
      previousPlaceholder: '_-_-_',
      conformedValue,
      placeholder: '_-_-_',
      // Reported DOM caret falls inside the removed middle cluster's old span.
      rawValue: PASTE_CONFORMED,
      currentCaretPosition: 4,
      placeholderChar: '_',
      caretTrapIndexes: []
    })

    assert.equal(Number.isInteger(caret), true)
    assert.ok(caret >= 0 && caret <= conformedValue.length)
    assert.ok(isClusterBoundary(conformedValue, caret))
  })
})

describe('characterMode: grapheme — guide, keepCharPositions, dynamic mask and pipe', () => {
  test('guide mode fills remaining slots with placeholder clusters; no-guide stops at the edit frontier', () => {
    // Guide on (default): two pasted clusters fill slots 0 and 1, the rest are
    // shown as the placeholder cluster.
    const guided = makeGraphemeBinding()
    guided.fireInput('é👩🏽‍💻', 8, 8) // 'é'(1) + emoji(7) = 8 UTF-16 units
    assert.equal(guided.input.value, 'é-👩🏽‍💻-_')
    assert.equal(guided.input.selectionEnd, 10)
    assert.ok(isClusterBoundary(guided.input.value, guided.input.selectionEnd))
    guided.binding.destroy()

    // Guide off: placeholder clusters are not appended.
    const unguided = makeGraphemeBinding({guide: false})
    unguided.fireInput('é👩🏽‍💻', 8, 8)
    assert.equal(unguided.input.value, 'é-👩🏽‍💻-')
    assert.equal(unguided.input.selectionEnd, 10)
    assert.ok(isClusterBoundary(unguided.input.value, unguided.input.selectionEnd))
    unguided.binding.destroy()
  })

  test('keepCharPositions preserves slot positions at cluster granularity', () => {
    // Cluster-space analogue of the core keepCharPositions deletion tests:
    // a run of regex slots `abc-2911`, deleting the `9` must leave `abc-2_11`
    // instead of reflowing the trailing digits.
    const keepMask = [/\S/, /\S/, /\S/, '-', /\S/, /\S/, /\S/, /\S/]
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    const binding = maskInput({
      inputElement: input,
      mask: keepMask,
      characterMode: 'grapheme',
      keepCharPositions: true
    })

    harness.fireInput('abc2911', 7, 7)
    assert.equal(input.value, 'abc-2911')

    // Delete the `9` at cluster/UTF-16 index 5 of `abc-2911`; post-edit value
    // `abc-211`, caret at offset 5.
    harness.fireInput('abc-211', 5, 5)
    assert.equal(input.value, 'abc-2_11')
    assert.equal(input.selectionEnd, 5)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))

    binding.destroy()
  })

  test('dynamic mask callback receives a UTF-16 caret and [] traps remain slot boundaries', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    const reportedCarets = []
    // Caret traps sit between mask slots; processCaretTraps records their
    // slot-coordinate positions ([1, 2, 3, 4] here).
    const dynamicMask = (rawValue, config) => {
      reportedCarets.push(config.currentCaretPosition)
      return [ANY_CLUSTER, '[]', '-', '[]', ANY_CLUSTER, '[]', '-', '[]', ANY_CLUSTER]
    }

    const binding = createTextMaskInputElement({
      inputElement: input,
      mask: dynamicMask,
      characterMode: 'grapheme'
    })

    // Drive the same controller through its vanilla-style update entry.
    input.value = PASTE_SAMPLE
    input.selectionStart = PASTE_SAMPLE_UTF16_LENGTH
    input.selectionEnd = PASTE_SAMPLE_UTF16_LENGTH
    binding.update(PASTE_SAMPLE)

    assert.equal(input.value, PASTE_CONFORMED)
    assert.equal(input.selectionEnd, 14)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))

    // The mask callback's currentCaretPosition is the DOM UTF-16 offset (12),
    // not the cluster count (3).
    assert.deepEqual(reportedCarets, [12])
  })

  test('pipe insertion reports UTF-16 indexes and the caret stays on a cluster boundary', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    let pipeConfig = null
    const pipe = (conformedValue, config) => {
      pipeConfig = config
      // Append one cluster (`🎉`, a surrogate pair = 2 UTF-16 units) and report
      // its start as a UTF-16 index into the returned value (the existing pipe
      // coordinate contract).
      return {value: `${conformedValue}🎉`, indexesOfPipedChars: [conformedValue.length]}
    }

    const binding = maskInput({
      inputElement: input,
      mask: THREE_CLUSTER_MASK,
      characterMode: 'grapheme',
      pipe
    })

    harness.fireInput(PASTE_SAMPLE, 12, 12)

    assert.equal(input.value, `${PASTE_CONFORMED}🎉`)
    assert.equal(input.value.length, 16) // 14 + 2 UTF-16 units for 🎉
    assert.equal(input.selectionEnd, 14) // caret at the start of the piped cluster
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))
    // The pipe receives the grapheme mode flag and the UTF-16 caret.
    assert.equal(pipeConfig.characterMode, 'grapheme')
    assert.equal(pipeConfig.currentCaretPosition, 12)

    binding.destroy()
  })

  test('pipe rejection restores the previous value and editing continues afterwards', () => {
    const harness = createFakeInput()
    const {input, listeners} = harness
    focusInput(input)

    // Reject any conformed value containing the flag cluster.
    const pipe = (conformedValue) => (conformedValue.includes('🇨🇳') ? false : conformedValue)

    const binding = maskInput({
      inputElement: input,
      mask: THREE_CLUSTER_MASK,
      characterMode: 'grapheme',
      pipe
    })

    // Establish an accepted value with two clusters (guide fills the last slot).
    harness.fireInput('é😀', 3, 3)
    assert.equal(input.value, 'é-😀-_')

    // The canonical paste is rejected by the pipe; the field reverts to the
    // previous conformed value.
    harness.fireInput(PASTE_SAMPLE, 12, 12)
    assert.equal(input.value, 'é-😀-_')

    // The event binding is still live and a subsequent accepted edit works.
    assert.equal(listeners.size, 1)
    harness.fireInput('é🎉', 3, 3)
    assert.equal(input.value, 'é-🎉-_')
    assert.equal(input.selectionEnd, 4)
    assert.ok(isClusterBoundary(input.value, input.selectionEnd))
    assert.equal(binding.textMaskInputElement.state.previousConformedValue, 'é-🎉-_')

    binding.destroy()
    assert.equal(listeners.size, 0)
  })
})

describe('characterMode: grapheme — configuration validation and runtime requirements', () => {
  test('rejects multi-cluster mask literals and placeholderChar before rewriting the input', () => {
    const harness = createFakeInput('untouched-value')
    const {input} = harness
    focusInput(input)

    assert.throws(
      () => maskInput({
        inputElement: input,
        mask: [ANY_CLUSTER, 'ab', ANY_CLUSTER], // 'ab' is two clusters
        characterMode: 'grapheme'
      }),
      /exactly one extended grapheme cluster/
    )
    // The input element was never rewritten.
    assert.equal(input.value, 'untouched-value')

    const second = createFakeInput('x')
    focusInput(second.input)
    assert.throws(
      () => maskInput({
        inputElement: second.input,
        mask: THREE_CLUSTER_MASK,
        characterMode: 'grapheme',
        placeholderChar: 'ab' // two clusters
      }),
      /placeholderChar/
    )
    assert.equal(second.input.value, 'x')

    const third = createFakeInput('y')
    focusInput(third.input)
    assert.throws(
      () => maskInput({
        inputElement: third.input,
        mask: [ANY_CLUSTER, 42, ANY_CLUSTER],
        characterMode: 'grapheme'
      }),
      /mask slot at index 1/
    )
    assert.equal(third.input.value, 'y')
  })

  test('core controller update also validates per-call grapheme config before touching the DOM', () => {
    const control = createTextMaskInputElement({})
    const harness = createFakeInput('core-untouched')
    focusInput(harness.input)

    assert.throws(
      () => control.update('core-untouched', {
        inputElement: harness.input,
        mask: [ANY_CLUSTER, 'two'],
        characterMode: 'grapheme'
      }),
      /exactly one extended grapheme cluster/
    )

    assert.equal(harness.input.value, 'core-untouched')
  })

  test('throws an explicit runtime error when Intl.Segmenter is unavailable', () => {
    const originalIntl = globalThis.Intl
    globalThis.Intl = {} // platform without the Segmenter API

    try {
      assert.throws(
        () => validateGraphemeMask(THREE_CLUSTER_MASK, '_'),
        /Intl\.Segmenter/
      )
    } finally {
      globalThis.Intl = originalIntl
    }

    // After restoring the platform API, normal operation works again.
    const result = conformToMask(PASTE_SAMPLE, THREE_CLUSTER_MASK, {
      characterMode: 'grapheme',
      currentCaretPosition: PASTE_SAMPLE_UTF16_LENGTH
    })
    assert.equal(result.conformedValue, PASTE_CONFORMED)
  })

  test('does not normalize combining accents: a decomposed cluster is preserved verbatim', () => {
    // 'e' + U+0301 combining acute (NFD) is one grapheme cluster but two
    // UTF-16 code units. It must be preserved exactly; Text Mask never
    // normalizes it to the precomposed U+00E9 form.
    const decomposedE = 'e\u0301'
    const decomposedSample = `${decomposedE}👩🏽‍💻🇨🇳`
    assert.equal(graphemes(decomposedSample).length, 3)

    const harness = makeGraphemeBinding()
    harness.fireInput(decomposedSample, decomposedSample.length, decomposedSample.length)

    const expected = `${decomposedE}-👩🏽‍💻-🇨🇳`
    assert.equal(harness.input.value, expected)
    // Our output stays NFD; NFC normalization yields the precomposed é.
    assert.notEqual(harness.input.value, harness.input.value.normalize('NFC'))
    assert.equal(harness.input.value.normalize('NFC'), 'é-👩🏽‍💻-🇨🇳'.normalize('NFC'))
    assert.equal(graphemes(harness.input.value)[0], decomposedE)
    assert.ok(isClusterBoundary(harness.input.value, harness.input.selectionEnd))

    harness.binding.destroy()
  })
})

describe('default mode (no characterMode) — phone mask regression comparison', () => {
  const PHONE_MASK = [
    '(', /\d/, /\d/, /\d/, ')', ' ',
    /\d/, /\d/, /\d/, '-',
    /\d/, /\d/, /\d/, /\d/
  ]

  test('vanilla event entry still conforms the ASCII phone mask and adjusts UTF-16 carets', () => {
    const harness = createFakeInput()
    const {input} = harness
    focusInput(input)

    const binding = maskInput({inputElement: input, mask: PHONE_MASK})

    // Paste ten digits at UTF-16 offset 10.
    harness.fireInput('1234567890', 10, 10)
    assert.equal(input.value, '(123) 456-7890')
    assert.equal(input.selectionEnd, 14)
    assert.equal(binding.textMaskInputElement.state.previousConformedValue, '(123) 456-7890')

    // Delete the final digit: post-edit value `(123) 456-789` with caret 13.
    harness.fireInput('(123) 456-789', 13, 13)
    assert.equal(input.value, '(123) 456-789_')
    assert.equal(input.selectionEnd, 13)

    // A rejected pipe still behaves as before in default mode.
    const pipeHarness = createFakeInput()
    focusInput(pipeHarness.input)
    const pipeControl = createTextMaskInputElement({
      inputElement: pipeHarness.input,
      mask: [/\d/, /\d/],
      pipe: (value) => (value === '99' ? false : value)
    })
    pipeControl.update('12')
    assert.equal(pipeHarness.input.value, '12')
    pipeControl.update('99')
    assert.equal(pipeHarness.input.value, '12') // rejection restores previous value
    pipeControl.update('34')
    assert.equal(pipeHarness.input.value, '34')

    binding.destroy()
  })

  test('conformToMask without characterMode keeps the original UTF-16 behavior', () => {
    const result = conformToMask('1234567890', PHONE_MASK)
    assert.equal(result.conformedValue, '(123) 456-7890')
  })
})

describe('browser example deliverable', () => {
  test('vanilla/example/grapheme.html wires the grapheme vanilla binding demo', () => {
    const here = path.dirname(fileURLToPath(import.meta.url))
    const exampleHtmlPath = path.resolve(here, '../../vanilla/example/grapheme.html')
    const exampleJsPath = path.resolve(here, '../../vanilla/example/grapheme-example.js')

    const html = readFileSync(exampleHtmlPath, 'utf8')
    const exampleJs = readFileSync(exampleJsPath, 'utf8')

    assert.match(html, /grapheme-example\.js/)
    assert.match(html, /Intl\.Segmenter/)
    assert.match(exampleJs, /from '\.\.\/src\/vanillaTextMask\.js'/)
    assert.match(exampleJs, /characterMode:\s*'grapheme'/)
    assert.match(exampleJs, /👩🏽‍💻/)
  })
})
