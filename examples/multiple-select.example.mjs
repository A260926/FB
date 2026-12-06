// Multiple-select usage example for this workspace.
//
// Run with Node.js >= 24 from the repository root:
//   node examples/multiple-select.example.mjs
//
// It boots the same DOM (jsdom), JSX-on-the-fly TypeScript transform and
// vendored Preact that the test suite uses, so the example exercises the real
// src/wrapper.js + src/autocomplete.js + src/status.js code. In a browser you
// would instead load the built bundle and call
// accessibleAutocomplete.enhanceSelectElement with the same options.

import { document, window, autocomplete, flush, closeDOM } from '../support/dom.mjs'

document.body.innerHTML = `
<form id="office-form">
  <label for="offices">申请科室/办公点（可多选）</label>
  <select id="offices" name="office" multiple required>
    <option value="sh-office">上海办公室</option>
    <option value="sh-home" selected>上海居家点</option>
    <option value="bj-office">北京办公室</option>
    <option value="gz-old" disabled>广州旧点（已停用）</option>
    <optgroup label="华东大区" disabled>
      <option value="hz-office">杭州办公室</option>
      <option value="nj-home" selected>南京居家点</option>
    </optgroup>
    <option value="cd-office">成都办公室</option>
  </select>
</form>`

const form = document.querySelector('#office-form')
const select = document.querySelector('#offices')

const wireEvents = []
select.addEventListener('input', () => wireEvents.push('input'))
select.addEventListener('change', () => wireEvents.push('change'))

autocomplete.enhanceSelectElement({
  selectElement: select,
  maxSelected: 5,
  // In multiple mode onConfirm receives a fresh array of the real option
  // values in native <option> order, AFTER the select was updated and the
  // bubbling input/change events were dispatched.
  onConfirm: (values) => {
    console.log('onConfirm(values):', values)
    console.log('FormData inside callback:', new window.FormData(form).getAll('office'))
  }
})

const input = document.getElementById('offices')
const typeQuery = async (query) => {
  input.value = query
  input.dispatchEvent(new window.Event('input', { bubbles: true }))
  await flush()
}
const clickCandidate = async (index) => {
  const candidate = document.querySelectorAll('#offices__listbox [role="option"]')[index]
  candidate.dispatchEvent(new window.MouseEvent('click', { bubbles: true }))
  await flush()
}
const clickRemove = async (value) => {
  const button = [...document.querySelectorAll('.autocomplete__selected-remove')]
    .find((el) => el.dataset.value === value)
  button.dispatchEvent(new window.MouseEvent('click', { bubbles: true }))
  await flush()
}

const wireValues = () => new window.FormData(form).getAll('office')
const chips = () => [...document.querySelectorAll('.autocomplete__selected-item')].map((el) => el.dataset.value)

await flush()
console.log('初始已选（含不可移除的禁用组默认项）:', wireValues(), '| 条目:', chips())

// Two candidates share the label “上海” but have distinct values/identities.
await typeQuery('上海')
console.log('查询“上海”的候选:', [...document.querySelectorAll('#offices__listbox [role="option"]')]
  .map((el) => `${el.textContent} [${el.dataset.value}]`))

// Confirm the first row (sh-office); sh-home was already selected by default.
await clickCandidate(0)
console.log('确认 sh-office 后:', wireValues(), '| 条目:', chips(), '| 事件:', wireEvents.join('>'))

// Remove the sh-home chip with its keyboard-operable remove button.
await clickRemove('sh-home')
console.log('移除 sh-home 后:', wireValues(), '| 条目:', chips(), '| 事件序列:', wireEvents.join('>'))
console.log('不可移除的禁用默认项仍在:', chips().includes('nj-home') ? 'yes' : 'no')

await closeDOM()
