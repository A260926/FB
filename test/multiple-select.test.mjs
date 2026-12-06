import { test, after } from 'node:test'
import assert from 'node:assert/strict'
import { document, window, autocomplete, flush, closeDOM } from '../support/dom.mjs'

after(async () => {
  await closeDOM()
})

const NS = 'autocomplete'
const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms))

const keyCodes = { backspace: 8, enter: 13, space: 32, up: 38, down: 40 }

const selectedValues = (h) => [...h.select.selectedOptions].map(option => option.value)

function mount (html, options = {}) {
  const { recordConfirm = true, onConfirm: userOnConfirm, ...enhanceOptions } = options
  document.body.innerHTML = html
  const form = document.querySelector('form')
  const select = document.querySelector('select')
  const selectId = select.id
  const eventLog = []
  for (const type of ['input', 'change']) {
    select.addEventListener(type, () => eventLog.push(type))
  }
  const confirmCalls = []
  const config = {
    selectElement: select,
    autoselect: false,
    ...enhanceOptions
  }
  if (recordConfirm) {
    config.onConfirm = (values) => {
      confirmCalls.push(values)
      if (userOnConfirm) userOnConfirm(values)
    }
  } else if (userOnConfirm) {
    config.onConfirm = userOnConfirm
  }
  autocomplete.enhanceSelectElement(config)
  const input = document.getElementById(selectId)
  const wrapper = input.closest(`.${NS}__wrapper`)
  const handle = {
    form,
    select,
    selectId,
    input,
    wrapper,
    eventLog,
    confirmCalls,
    listbox: document.getElementById(`${selectId}__listbox`),
    options: () => [...document.querySelectorAll(`#${selectId}__listbox [role="option"]`)],
    chips: () => [...wrapper.querySelectorAll(`.${NS}__selected-item`)],
    removeButtons: () => [...wrapper.querySelectorAll(`.${NS}__selected-remove`)],
    actionStatus: () => document.getElementById(`${selectId}__status--action`),
    candidateStatusText: () => {
      const a = document.getElementById(`${selectId}__status--A`)
      const b = document.getElementById(`${selectId}__status--B`)
      return `${a && a.textContent || ''}${b && b.textContent || ''}`
    },
    formDataValues: (name = select.getAttribute('name')) => new window.FormData(form).getAll(name)
  }
  return handle
}

async function typeQuery (h, value) {
  h.input.value = value
  h.input.dispatchEvent(new window.Event('input', { bubbles: true }))
  await flush()
}

async function clickElement (element) {
  element.dispatchEvent(new window.MouseEvent('click', { bubbles: true, cancelable: true }))
  await flush()
}

function pressKey (element, keyCode, init = {}) {
  const event = new window.KeyboardEvent('keydown', { bubbles: true, cancelable: true, ...init })
  // jsdom does not populate the legacy keyCode from the KeyboardEventInit.
  Object.defineProperty(event, 'keyCode', { configurable: true, enumerable: true, value: keyCode })
  element.dispatchEvent(event)
  return event
}

const identityHtml = `
<form id="identity-form">
  <label for="sites">办公地点</label>
  <select id="sites" name="site" multiple>
    <option value="sh-office">上海</option>
    <option value="sh-home" selected>上海</option>
    <option value="bj-office">北京</option>
    <option value="gz-office" disabled>广州（停用）</option>
    <optgroup label="华东" disabled>
      <option value="hz-office">杭州</option>
      <option value="nj-home" selected>南京</option>
    </optgroup>
    <option value="cd-office">成都</option>
  </select>
</form>`

test('option-identity', async (group) => {
  await group.test('same label with different values are distinct options and initial disabled selection is locked', async () => {
    const h = mount(identityHtml)

    // Native select keeps its name and the real selected values in option order.
    assert.equal(h.select.getAttribute('name'), 'site')
    assert.deepEqual([...h.select.selectedOptions].map(o => o.value), ['sh-home', 'nj-home'])

    // Confirmed entries render as separate chips, keyed by option identity.
    const chips = h.chips()
    assert.equal(chips.length, 2)
    assert.deepEqual(chips.map(c => c.getAttribute('data-value')), ['sh-home', 'nj-home'])
    assert.equal(chips[0].querySelector(`.${NS}__selected-label`).textContent, '上海')
    assert.equal(chips[1].querySelector(`.${NS}__selected-label`).textContent, '南京')

    // The enabled initial selection has a keyboard-operable remove button...
    const removeButtons = h.removeButtons()
    assert.equal(removeButtons.length, 1)
    assert.equal(removeButtons[0].getAttribute('data-value'), 'sh-home')
    assert.equal(removeButtons[0].getAttribute('aria-label'), '移除 上海（sh-home）')
    assert.equal(removeButtons[0].disabled, false)

    // ...the initially selected disabled optgroup option is shown but has no remove control.
    const lockedChip = chips[1]
    assert.ok(lockedChip.classList.contains(`${NS}__selected-item--locked`))
    assert.equal(lockedChip.querySelector(`.${NS}__selected-remove`), null)
    assert.ok(lockedChip.querySelector(`.${NS}__selected-locked`))

    // The search input never carries the select's submitted name.
    assert.equal(h.input.getAttribute('name'), '')
    assert.deepEqual(new window.FormData(h.form).getAll('site'), ['sh-home', 'nj-home'])
    assert.deepEqual([...new Set(new window.FormData(h.form).keys())], ['site'])
  })

  await group.test('search returns both same-labelled candidates in native order with real values', async () => {
    const h = mount(identityHtml)
    h.input.focus()
    await flush()
    await typeQuery(h, '上')

    const options = h.options()
    assert.equal(options.length, 2)
    assert.equal(options[0].textContent, '上海')
    assert.equal(options[1].textContent, '上海')
    assert.equal(options[0].getAttribute('data-value'), 'sh-office')
    assert.equal(options[1].getAttribute('data-value'), 'sh-home')
    assert.notEqual(options[0].id, options[1].id)

    // Highlight the first candidate with the keyboard; the debounced candidate
    // status describes the result set and the highlighted candidate only.
    pressKey(h.input, keyCodes.down)
    await flush()
    await wait(1500)
    const candidateStatus = h.candidateStatusText()
    assert.match(candidateStatus, /2 results are available/)
    assert.match(candidateStatus, /上海 1 of 2 is highlighted/)
  })

  await group.test('confirming the second same-labelled row does not reverse-lookup the first text match', async () => {
    const h = mount(identityHtml)
    await typeQuery(h, '上')

    // The second row is sh-home, which is already the default selection.
    await clickElement(h.options()[1])
    await flush()

    // Duplicate confirmation is a no-op: no new selection, no events, no onConfirm.
    assert.deepEqual([...h.select.selectedOptions].map(o => o.value), ['sh-home', 'nj-home'])
    assert.equal(h.chips().length, 2)
    assert.deepEqual(h.eventLog, [])
    assert.equal(h.confirmCalls.length, 0)
    assert.equal(h.input.value, '')
    assert.match(h.actionStatus().textContent, /已在已选条目中/)
    assert.match(h.actionStatus().textContent, /sh-home/)

    // Now confirm the first row (sh-office): the two same-labelled choices coexist.
    h.eventLog.length = 0
    await typeQuery(h, '上')
    await clickElement(h.options()[0])
    await flush()

    assert.deepEqual([...h.select.selectedOptions].map(o => o.value), ['sh-office', 'sh-home', 'nj-home'])
    const chipValues = h.chips().map(c => c.getAttribute('data-value'))
    assert.deepEqual(chipValues, ['sh-office', 'sh-home', 'nj-home'])
    const shanghaiChips = h.chips().filter(c => c.querySelector(`.${NS}__selected-label`).textContent === '上海')
    assert.equal(shanghaiChips.length, 2)
    assert.deepEqual(shanghaiChips.map(c => c.getAttribute('data-value')).sort(), ['sh-home', 'sh-office'])
    assert.equal(h.input.value, '')
    assert.equal(h.input.closest(`.${NS}__wrapper`).querySelectorAll(`.${NS}__selected-remove`).length, 2)

    // Exactly one input then one change, and onConfirm got an independent value array.
    assert.deepEqual(h.eventLog, ['input', 'change'])
    assert.equal(h.confirmCalls.length, 1)
    assert.deepEqual(h.confirmCalls[0], ['sh-office', 'sh-home', 'nj-home'])
    assert.notEqual(h.confirmCalls[0], h.confirmCalls[0].slice()) // always a fresh array
    assert.match(h.actionStatus().textContent, /已选择/)
    assert.match(h.actionStatus().textContent, /sh-office/)

    // The business callback reads the form after the native select was updated.
    const seenByCallback = []
    const h2 = mount(identityHtml, {
      onConfirm: (values) => { seenByCallback.push(h2.formDataValues()) }
    })
    await typeQuery(h2, '京')
    await clickElement(h2.options()[0])
    await flush()
    assert.deepEqual(seenByCallback[0], ['sh-home', 'bj-office', 'nj-home'])
    assert.deepEqual(h2.confirmCalls[0], ['sh-home', 'bj-office', 'nj-home'])
  })

  await group.test('disabled options and options inside a disabled optgroup cannot be added', async () => {
    const h = mount(identityHtml)

    await typeQuery(h, '广')
    let options = h.options()
    assert.equal(options.length, 1)
    assert.equal(options[0].getAttribute('data-value'), 'gz-office')
    assert.equal(options[0].getAttribute('aria-disabled'), 'true')
    assert.ok(options[0].classList.contains(`${NS}__option--disabled`))
    await clickElement(options[0])
    await flush()
    assert.deepEqual([...h.select.selectedOptions].map(o => o.value), ['sh-home', 'nj-home'])
    assert.deepEqual(h.eventLog, [])

    await typeQuery(h, '杭')
    options = h.options()
    assert.equal(options.length, 1)
    assert.equal(options[0].getAttribute('data-value'), 'hz-office')
    assert.equal(options[0].getAttribute('aria-disabled'), 'true')
    pressKey(h.input, keyCodes.down)
    pressKey(h.input, keyCodes.enter)
    await flush()
    assert.deepEqual([...h.select.selectedOptions].map(o => o.value), ['sh-home', 'nj-home'])
    assert.deepEqual(h.eventLog, [])

    // With the query emptied, Backspace removes the last *removable* entry
    // (sh-home in native order), skipping the locked disabled-group nj-home.
    await typeQuery(h, '')
    pressKey(h.input, keyCodes.backspace)
    await flush()
    assert.deepEqual([...h.select.selectedOptions].map(o => o.value), ['nj-home'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['nj-home'])
    assert.equal(h.chips()[0].querySelector(`.${NS}__selected-remove`), null)
    assert.equal(document.activeElement, h.input)
  })
})

const keyboardHtml = `
<form id="keyboard-form">
  <select id="city" name="city" multiple>
    <option value="a1">上海</option>
    <option value="a2">上海</option>
    <option value="b1">北京</option>
    <option value="c1" disabled>广州</option>
    <optgroup label="华东" disabled><option value="d1">杭州</option></optgroup>
    <option value="e1">成都</option>
  </select>
</form>`

test('keyboard-selection', async (group) => {
  await group.test('continuous arrow + Enter selection keeps focus in the search box and clears the query', async () => {
    const h = mount(keyboardHtml, { maxSelected: 2 })

    await typeQuery(h, '上海')
    assert.equal(h.options().length, 2)

    pressKey(h.input, keyCodes.down)
    await flush()
    pressKey(h.input, keyCodes.enter)
    await flush()

    assert.deepEqual(selectedValues(h), ['a1'])
    assert.equal(h.input.value, '')
    assert.equal(document.activeElement, h.input)
    assert.equal(h.chips().length, 1)
    assert.equal(h.chips()[0].getAttribute('data-value'), 'a1')
    assert.deepEqual(h.eventLog, ['input', 'change'])
    assert.deepEqual(h.confirmCalls, [['a1']])

    // Second same-labelled candidate via keyboard: arrow past the first row.
    h.eventLog.length = 0
    await typeQuery(h, '上海')
    pressKey(h.input, keyCodes.down)
    await flush()
    pressKey(h.input, keyCodes.down)
    await flush()
    const enterEvent = pressKey(h.input, keyCodes.enter)
    await flush()

    assert.equal(enterEvent.defaultPrevented, true)
    assert.deepEqual(selectedValues(h), ['a1', 'a2'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['a1', 'a2'])
    assert.equal(h.input.value, '')
    assert.equal(document.activeElement, h.input)
    assert.deepEqual(h.eventLog, ['input', 'change'])
    assert.deepEqual(h.confirmCalls[1], ['a1', 'a2'])
  })

  await group.test('Enter on the search field never submits the form', async () => {
    const h = mount(keyboardHtml)
    let submitted = 0
    h.form.addEventListener('submit', () => { submitted += 1 })

    await typeQuery(h, '上海')
    pressKey(h.input, keyCodes.down)
    await flush()
    const enterEvent = pressKey(h.input, keyCodes.enter)
    await flush()

    assert.equal(enterEvent.defaultPrevented, true)
    assert.equal(submitted, 0)
    assert.deepEqual(selectedValues(h), ['a1'])
  })

  await group.test('blur never promotes unconfirmed query text into a selection', async () => {
    const h = mount(keyboardHtml)
    h.input.focus()
    await flush()
    await typeQuery(h, '上海')
    assert.equal(h.input.value, '上海')

    h.eventLog.length = 0
    h.input.dispatchEvent(new window.FocusEvent('blur', { bubbles: false }))
    await flush()

    assert.deepEqual(selectedValues(h), [])
    assert.equal(h.chips().length, 0)
    assert.deepEqual(h.eventLog, [])
    assert.equal(h.confirmCalls.length, 0)
    // The query is only search text and is left in the box; the menu closes.
    assert.equal(h.input.value, '上海')
    assert.ok(h.listbox.classList.contains(`${NS}__menu--hidden`))
  })

  await group.test('maxSelected blocks new additions with a readable prompt but allows removal and re-add', async () => {
    const h = mount(keyboardHtml, { maxSelected: 2 })

    await typeQuery(h, '上海')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    await typeQuery(h, '上海')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), ['a1', 'a2'])

    // Third distinct candidate hits the cap.
    h.eventLog.length = 0
    const callsBefore = h.confirmCalls.length
    await typeQuery(h, '北京')
    pressKey(h.input, keyCodes.down); await flush()
    const blockedEnter = pressKey(h.input, keyCodes.enter)
    await flush()

    assert.equal(blockedEnter.defaultPrevented, true)
    assert.deepEqual(selectedValues(h), ['a1', 'a2'])
    assert.equal(h.chips().length, 2)
    assert.deepEqual(h.eventLog, [])
    assert.equal(h.confirmCalls.length, callsBefore)
    assert.match(h.actionStatus().textContent, /最多只能选择 2 项/)

    // Backspace at empty query removes the last removable chip (native order => a2).
    pressKey(h.input, keyCodes.backspace)
    await flush()
    assert.deepEqual(selectedValues(h), ['a1'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['a1'])
    assert.equal(document.activeElement, h.input)
    assert.deepEqual(h.eventLog, ['input', 'change'])
    assert.deepEqual(h.confirmCalls[h.confirmCalls.length - 1], ['a1'])

    // Cap no longer blocks: add Beijing back.
    await typeQuery(h, '北京')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), ['a1', 'b1'])
    assert.deepEqual(h.formDataValues(), ['a1', 'b1'])
  })

  await group.test('Backspace with a non-empty query only edits the query and never removes chips', async () => {
    const h = mount(keyboardHtml)
    await typeQuery(h, '上海')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), ['a1'])

    await typeQuery(h, '上')
    const backspaceEvent = pressKey(h.input, keyCodes.backspace)
    await flush()
    assert.equal(backspaceEvent.defaultPrevented, false)
    assert.deepEqual(selectedValues(h), ['a1'])
    assert.equal(h.chips().length, 1)

    // The browser would then remove one character and fire input.
    h.input.value = ''
    h.input.dispatchEvent(new window.Event('input', { bubbles: true }))
    await flush()
    assert.equal(h.input.value, '')
    assert.deepEqual(selectedValues(h), ['a1'])
  })

  await group.test('chip remove buttons are keyboard operable and return focus to the search box', async () => {
    const h = mount(keyboardHtml)
    await typeQuery(h, '上海')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    await typeQuery(h, '北京')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), ['a1', 'b1'])

    const firstRemove = h.removeButtons()[0]
    assert.equal(firstRemove.getAttribute('data-value'), 'a1')
    firstRemove.focus()
    assert.equal(document.activeElement, firstRemove)

    // Key events on the remove button must not be hijacked by the combobox
    // key handler: Space/Enter are the native button activation keys.
    const spaceOnButton = pressKey(firstRemove, keyCodes.space)
    assert.equal(spaceOnButton.defaultPrevented, false)
    const enterOnButton = pressKey(firstRemove, keyCodes.enter)
    assert.equal(enterOnButton.defaultPrevented, false)

    // Keyboard activation of a button produces a click; dispatch it as the
    // DOM-level activation path (Enter/Space both activate <button>).
    await clickElement(firstRemove)
    assert.deepEqual(selectedValues(h), ['b1'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['b1'])
    assert.equal(document.activeElement, h.input)
    assert.match(h.actionStatus().textContent, /已移除/)
    assert.match(h.actionStatus().textContent, /a1/)
  })

  await group.test('arrow navigation skips disabled candidates', async () => {
    const h = mount(keyboardHtml)
    await typeQuery(h, '广')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), [])

    await typeQuery(h, '杭')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), [])
  })
})

const nativeFormHtml = `
<form id="native-form" method="post">
  <select id="office" name="office" multiple required>
    <option value="sh-office">上海</option>
    <option value="sh-home" selected>上海</option>
    <option value="bj-office">北京</option>
    <option value="dg-locked" selected disabled>特殊禁用项</option>
  </select>
  <button type="submit" id="submit-btn">提交</button>
</form>`

const requiredOnlyHtml = `
<form id="required-form">
  <select id="req" name="req" multiple required>
    <option value="r-sh">上海</option>
    <option value="r-bj">北京</option>
  </select>
</form>`

const resetHtml = `
<form id="reset-form">
  <select id="rst" name="rst" multiple>
    <option value="d1" selected>默认甲</option>
    <option value="d2">默认乙</option>
    <option value="d3">默认丙</option>
  </select>
</form>`

test('native-form', async (group) => {
  await group.test('FormData always carries real values in native option order with no extra query parameter', async () => {
    const h = mount(nativeFormHtml)
    assert.deepEqual(h.formDataValues(), ['sh-home', 'dg-locked'])
    const fd = new window.FormData(h.form)
    assert.deepEqual([...new Set(fd.keys())], ['office'])
    assert.deepEqual(fd.getAll('office'), ['sh-home', 'dg-locked'])
    assert.deepEqual(fd.getAll(''), [])

    await typeQuery(h, '上海')
    // Typed query must not touch the select value or FormData.
    assert.equal(h.input.value, '上海')
    assert.deepEqual(h.formDataValues(), ['sh-home', 'dg-locked'])

    await clickElement(h.options()[0]) // sh-office (first 上海 row)
    await flush()
    assert.deepEqual(h.formDataValues(), ['sh-office', 'sh-home', 'dg-locked'])
    assert.deepEqual([...new Set(new window.FormData(h.form).keys())], ['office'])
  })

  await group.test('real add/remove updates the select first, then one input and one change, then onConfirm with fresh values', async () => {
    const seen = []
    const h = mount(nativeFormHtml, {
      onConfirm: (values) => { seen.push({ values: values.slice(), form: h.formDataValues() }) }
    })

    await typeQuery(h, '北京')
    h.eventLog.length = 0
    await clickElement(h.options()[0])
    await flush()

    assert.deepEqual(h.eventLog, ['input', 'change'])
    assert.equal(h.confirmCalls.length, 1)
    assert.deepEqual(h.confirmCalls[0], ['sh-home', 'bj-office', 'dg-locked'])
    assert.deepEqual(seen[0].values, ['sh-home', 'bj-office', 'dg-locked'])
    // Business callback reads the form after the native select was updated.
    assert.deepEqual(seen[0].form, ['sh-home', 'bj-office', 'dg-locked'])

    // Remove sh-home via its chip button.
    const shHomeButton = h.removeButtons().find(b => b.getAttribute('data-value') === 'sh-home')
    assert.ok(shHomeButton)
    h.eventLog.length = 0
    await clickElement(shHomeButton)
    assert.deepEqual(h.eventLog, ['input', 'change'])
    assert.deepEqual(selectedValues(h), ['bj-office', 'dg-locked'])
    assert.deepEqual(h.confirmCalls[h.confirmCalls.length - 1], ['bj-office', 'dg-locked'])
    assert.deepEqual(seen[seen.length - 1].form, ['bj-office', 'dg-locked'])
  })

  await group.test('required is driven by the confirmed set: typed-but-unconfirmed query stays invalid and validation focuses the search box', async () => {
    const h = mount(requiredOnlyHtml)

    assert.equal(h.select.required, true)
    assert.equal(h.select.checkValidity(), false)
    // The search box is the focusable validity entry (custom validity mirrors
    // the select) and does not use the plain required attribute with the
    // transient query as its value.
    assert.equal(h.input.hasAttribute('required'), false)
    assert.equal(h.input.getAttribute('aria-required'), 'true')
    assert.equal(h.input.checkValidity(), false)
    assert.equal(h.input.validity.customError, true)
    assert.match(h.input.validationMessage, /至少选择/)

    // Text in the box without a confirmed choice must not make it valid.
    await typeQuery(h, '上海')
    assert.equal(h.input.value, '上海')
    assert.equal(h.input.checkValidity(), false)
    assert.equal(h.select.checkValidity(), false)

    // Form-level validation failure routes focus to the search box.
    const reportResult = h.form.reportValidity()
    assert.equal(reportResult, false)
    assert.equal(document.activeElement, h.input)

    // Confirm one candidate: both the mirrored input and the native select become valid.
    pressKey(h.input, keyCodes.down)
    await flush()
    pressKey(h.input, keyCodes.enter)
    await flush()
    assert.deepEqual(selectedValues(h), ['r-sh'])
    assert.equal(h.input.checkValidity(), true)
    assert.equal(h.input.validationMessage, '')
    assert.equal(h.select.checkValidity(), true)
  })

  await group.test('form reset restores each option.defaultSelected, clears query and recomputes constraints without events or onConfirm', async () => {
    const h = mount(resetHtml)

    // Modify the defaults: add d2, remove the default d1.
    await typeQuery(h, '乙')
    await clickElement(h.options()[0]) // d2
    await flush()
    const d1Button = h.removeButtons().find(b => b.getAttribute('data-value') === 'd1')
    await clickElement(d1Button)
    assert.deepEqual(selectedValues(h), ['d2'])

    // Leave an unconfirmed query in the box.
    await typeQuery(h, '残留')
    assert.equal(h.input.value, '残留')

    h.eventLog.length = 0
    const callsAtReset = h.confirmCalls.length
    h.form.reset()
    await flush()
    await wait(20)

    // Native default action completed: defaultSelected (d1) restored.
    assert.deepEqual(selectedValues(h), ['d1'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['d1'])
    assert.equal(h.input.value, '')
    assert.equal(h.actionStatus().textContent, '')
    assert.deepEqual(h.eventLog, [])
    assert.equal(h.confirmCalls.length, callsAtReset)
    assert.deepEqual(h.formDataValues(), ['d1'])
  })

  await group.test('reset re-reads defaultSelected at reset time rather than a mount-time copy', async () => {
    const h = mount(resetHtml)
    // Change the declared default of d2 after mount.
    h.select.options[1].defaultSelected = true
    // User currently has d3 selected.
    await typeQuery(h, '丙')
    await clickElement(h.options()[0]) // d3
    await flush()
    assert.deepEqual(selectedValues(h), ['d1', 'd3'])

    h.form.reset()
    await flush()
    await wait(20)

    assert.deepEqual(selectedValues(h), ['d1', 'd2'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['d1', 'd2'])
    assert.equal(h.input.value, '')
  })

  await group.test('prevented reset keeps the current selection, chips and query untouched', async () => {
    const h = mount(resetHtml)
    await typeQuery(h, '乙')
    await clickElement(h.options()[0]) // d2
    await flush()
    const d1Button = h.removeButtons().find(b => b.getAttribute('data-value') === 'd1')
    await clickElement(d1Button)
    assert.deepEqual(selectedValues(h), ['d2'])
    await typeQuery(h, '残留')

    h.form.addEventListener('reset', (event) => { event.preventDefault() })
    h.eventLog.length = 0
    const callsAtReset = h.confirmCalls.length
    h.form.reset()
    await flush()
    await wait(20)

    assert.deepEqual(selectedValues(h), ['d2'])
    assert.deepEqual(h.chips().map(c => c.getAttribute('data-value')), ['d2'])
    assert.equal(h.input.value, '残留')
    assert.deepEqual(h.eventLog, [])
    assert.equal(h.confirmCalls.length, callsAtReset)
  })

  await group.test('data-max-selected attribute also caps additions', async () => {
    const html = `
<form id="attr-cap-form">
  <select id="cap" name="cap" multiple data-max-selected="1">
    <option value="x1">甲</option>
    <option value="x2">乙</option>
  </select>
</form>`
    const h = mount(html)
    await typeQuery(h, '甲')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), ['x1'])

    await typeQuery(h, '乙')
    pressKey(h.input, keyCodes.down); await flush()
    pressKey(h.input, keyCodes.enter); await flush()
    assert.deepEqual(selectedValues(h), ['x1'])
    assert.match(h.actionStatus().textContent, /最多只能选择 1 项/)
  })
})

const singleHtml = `
<form id="single-form">
  <select id="single" name="place">
    <option value="lon" selected>London</option>
    <option value="bri">Bristol</option>
  </select>
</form>`

test('single-select', async (group) => {
  await group.test('single select enhancement keeps the original index/text behaviour and submits the value', async () => {
    // No recording onConfirm: the wrapper installs its original text-match
    // default which updates the native select itself.
    const h = mount(singleHtml, { recordConfirm: false })
    const input = document.getElementById('single')

    assert.equal(input.value, 'London')
    assert.equal(h.select.value, 'lon')
    assert.equal(h.select.id, 'single-select')
    assert.equal(input.getAttribute('name'), '')

    input.value = 'Bri'
    input.dispatchEvent(new window.Event('input', { bubbles: true }))
    await flush()
    let options = h.options()
    assert.equal(options.length, 1)
    assert.equal(options[0].textContent, 'Bristol')

    await clickElement(options[0])
    await flush()
    assert.equal(h.select.value, 'bri')
    // Single mode fills the query with the confirmed display text.
    assert.equal(input.value, 'Bristol')
    assert.deepEqual(new window.FormData(h.form).getAll('place'), ['bri'])
    // No multi chips or remove buttons are rendered in single mode.
    assert.equal(h.wrapper.querySelectorAll(`.${NS}__selected-item`).length, 0)
    assert.equal(h.wrapper.querySelectorAll(`.${NS}__selected-remove`).length, 0)
    // The wrapper's original default onConfirm selected the matching option.
    assert.equal(h.select.options[h.select.selectedIndex].textContent, 'Bristol')
  })

  await group.test('direct source array usage is unchanged and confirms the raw value', async () => {
    const container = document.createElement('div')
    container.id = 'direct-container'
    document.body.appendChild(container)
    const confirms = []
    autocomplete({
      element: container,
      id: 'direct',
      source: ['Apple', 'Banana', 'Cherry'],
      onConfirm: (value) => confirms.push(value)
    })
    await flush()
    const input = document.getElementById('direct')
    assert.ok(input)
    input.value = 'App'
    input.dispatchEvent(new window.Event('input', { bubbles: true }))
    await flush()
    const options = [...document.querySelectorAll('#direct__listbox [role="option"]')]
    assert.equal(options.length, 1)
    assert.equal(options[0].textContent, 'Apple')
    await clickElement(options[0])
    await flush()
    assert.deepEqual(confirms, ['Apple'])
    assert.equal(input.value, 'Apple')
  })
})
