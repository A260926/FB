// Browser demo for Text Mask `characterMode: 'grapheme'`.
//
// Run from the repository root with any static file server, for example:
//   python3 -m http.server 8000
// then open:
//   http://localhost:8000/vanilla/example/grapheme.html
//
// The source modules use explicit ESM extensions so the page can load the real
// vanilla binding (and therefore the real core controller) directly, without a
// bundler. Grapheme segmentation uses the platform Intl.Segmenter API
// (Chrome/Edge 87+, Firefox 70+, Safari 14.1+). The mode never normalizes
// combining marks or rewrites clusters.

import maskInput from '../src/vanillaTextMask.js'

const SAMPLE = 'é👩🏽‍💻🇨🇳' // é + woman-technologist ZWJ sequence + China flag
const REPLACEMENT = '😀'

const input = document.getElementById('grapheme-input')
const readoutValue = document.getElementById('readout-value')
const readoutCaret = document.getElementById('readout-caret')
const readoutCoords = document.getElementById('readout-coords')
const readoutBoundary = document.getElementById('readout-boundary')
const logEl = document.getElementById('event-log')

const segmenter = new Intl.Segmenter(undefined, {granularity: 'grapheme'})

function clustersOf(value) {
  return Array.from(segmenter.segment(value), (segment) => ({
    cluster: segment.segment,
    start: segment.index,
    end: segment.index + segment.segment.length
  }))
}

function isClusterBoundary(value, offset) {
  if (offset === 0 || offset === value.length) {
    return true
  }

  return clustersOf(value).some((cluster) => (
    offset === cluster.start || offset === cluster.end
  ))
}

function log(message, kind = 'info') {
  const line = document.createElement('div')
  line.className = `log-line log-${kind}`
  const time = new Date().toLocaleTimeString()
  line.textContent = `[${time}] ${message}`
  logEl.appendChild(line)
  logEl.scrollTop = logEl.scrollHeight
}

function renderReadout() {
  const value = input.value
  const clusters = clustersOf(value)
  const caret = input.selectionEnd ?? 0
  const boundary = isClusterBoundary(value, caret)

  readoutValue.textContent = JSON.stringify(value)
  readoutCaret.textContent = `selectionStart=${input.selectionStart} selectionEnd=${input.selectionEnd}`
  readoutCoords.textContent = `UTF-16 length=${value.length} · grapheme clusters=${clusters.length}`
  readoutBoundary.textContent = boundary ? 'caret is on a cluster boundary ✓' : 'caret is INSIDE a cluster ✗'
  readoutBoundary.className = boundary ? 'badge badge-ok' : 'badge badge-bad'
}

// The real vanilla event binding: every `input` event runs the core controller
// with characterMode 'grapheme'.
const masked = maskInput({
  inputElement: input,
  characterMode: 'grapheme',
  // Three arbitrary non-empty cluster slots separated by hyphens. The regex
  // is invoked with the complete cluster string (here `/./u` accepts any
  // non-empty cluster, including multi-code-unit emoji and accented letters).
  mask: [/./u, '-', /./u, '-', /./u]
})

// Our own readout listener runs after the mask binding's listener (it was
// registered later), so it observes the final masked DOM state.
input.addEventListener('input', () => {
  renderReadout()
})

function dispatchInputEvent() {
  input.dispatchEvent(new Event('input', {bubbles: true}))
}

function focusAndSelect(start, end) {
  input.focus()
  input.setSelectionRange(start, end)
}

// Find the middle data slot cluster in the currently rendered `a-b-c` shape.
// In `é-👩🏽‍💻-🇨🇳` the cluster sequence is [é, -, 👩🏽‍💻, -, 🇨🇳], so index 2 is
// the middle regex slot.
function middleDataCluster() {
  const clusters = clustersOf(input.value)
  return clusters[2]
}

// 1) Paste the raw cluster sample exactly as a browser paste would deliver it.
document.getElementById('btn-paste').addEventListener('click', () => {
  input.value = SAMPLE
  focusAndSelect(SAMPLE.length, SAMPLE.length)
  dispatchInputEvent()
  log(`paste ${JSON.stringify(SAMPLE)} (${SAMPLE.length} UTF-16 units, ${clustersOf(SAMPLE).length} clusters) → ${JSON.stringify(input.value)}; caret=${input.selectionEnd}`, 'paste')
  renderReadout()
})

// 2) Select the middle cluster and replace it with another cluster, driving the
//    same input event entry the binding listens to.
document.getElementById('btn-replace').addEventListener('click', () => {
  const target = middleDataCluster()
  if (!target) {
    log('Please run “Paste sample” first.', 'warn')
    return
  }

  focusAndSelect(target.start, target.end) // the selection covers the whole cluster
  const before = input.value
  input.value = before.slice(0, target.start) + REPLACEMENT + before.slice(target.end)
  const caretAfterInsert = target.start + REPLACEMENT.length
  focusAndSelect(caretAfterInsert, caretAfterInsert)
  dispatchInputEvent()

  log(
    `inner selection replacement: ${JSON.stringify(target.cluster)} (UTF-16 [${target.start},${target.end})) ` +
    `→ ${JSON.stringify(REPLACEMENT)}; result=${JSON.stringify(input.value)}; caret=${input.selectionEnd}`,
    'edit'
  )
  renderReadout()
})

// 3) Delete the entire middle cluster (Backspace-style atomic removal).
document.getElementById('btn-delete').addEventListener('click', () => {
  const target = middleDataCluster()
  if (!target) {
    log('Please run “Paste sample” first.', 'warn')
    return
  }

  focusAndSelect(target.start, target.end)
  const before = input.value
  input.value = before.slice(0, target.start) + before.slice(target.end)
  focusAndSelect(target.start, target.start)
  dispatchInputEvent()

  log(
    `whole-cluster deletion of ${JSON.stringify(target.cluster)} (UTF-16 [${target.start},${target.end})); ` +
    `result=${JSON.stringify(input.value)}; caret=${input.selectionEnd} (boundary=${isClusterBoundary(input.value, input.selectionEnd)})`,
    'delete'
  )
  renderReadout()
})

// 4) Delete only the first separator hyphen and show the mask restores it
//    without touching the neighbouring clusters.
document.getElementById('btn-separator').addEventListener('click', () => {
  const clusters = clustersOf(input.value)
  const separator = clusters[1] // the first '-' literal slot
  if (!separator || separator.cluster !== '-') {
    log('Please run “Paste sample” first.', 'warn')
    return
  }

  const before = input.value
  input.value = before.slice(0, separator.start) + before.slice(separator.end)
  focusAndSelect(separator.start, separator.start)
  dispatchInputEvent()

  log(
    `separator-only deletion of '-' at UTF-16 ${separator.start}; ` +
    `result=${JSON.stringify(input.value)}; adjacent clusters preserved`,
    'delete'
  )
  renderReadout()
})

document.getElementById('btn-clear-log').addEventListener('click', () => {
  logEl.innerHTML = ''
})

// Initial render of the (empty) masked field.
renderReadout()
log('Grapheme mode ready. Try the buttons, or type / paste / Backspace directly in the input.', 'info')
log(`Intl.Segmenter available: ${typeof Intl !== 'undefined' && typeof Intl.Segmenter === 'function'}`, 'info')

// Expose the binding for manual debugging in the devtools console.
window.graphemeMaskDemo = masked
