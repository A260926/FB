import { createElement, Component } from 'preact' /** @jsx createElement */
import Status from './status'
import DropdownArrowDown from './dropdown-arrow-down'

const IS_PREACT = process.env.COMPONENT_LIBRARY === 'PREACT'
const IS_REACT = process.env.COMPONENT_LIBRARY === 'REACT'

const keyCodes = {
  8: 'backspace',
  13: 'enter',
  27: 'escape',
  32: 'space',
  38: 'up',
  40: 'down'
}

// Multiple mode identifies candidates by their native <option> identity
// (their index in select.options), never by their display text or value
// alone: two options may share a label (and even a value) and are still
// distinct selectable entries.
const optionKey = (optionIndex) => `option-${optionIndex}`

function optionIsDisabled (option) {
  if (!option) return true
  if (option.disabled) return true
  const parent = option.parentElement
  return !!parent && parent.tagName === 'OPTGROUP' && parent.disabled
}

function candidateFromOption (option, optionIndex) {
  return {
    key: optionKey(optionIndex),
    optionIndex,
    value: option.value,
    label: option.textContent || option.innerText || '',
    disabled: optionIsDisabled(option)
  }
}

function readEntriesFromSelect (select, { useDefaultSelected = false } = {}) {
  const entries = []
  if (!select) return entries
  for (let optionIndex = 0; optionIndex < select.options.length; optionIndex += 1) {
    const option = select.options[optionIndex]
    const isSelected = useDefaultSelected ? option.defaultSelected : option.selected
    if (isSelected) {
      entries.push(candidateFromOption(option, optionIndex))
    }
  }
  // Chips are always presented in native option order.
  entries.sort((a, b) => a.optionIndex - b.optionIndex)
  return entries
}

function escapeHtml (value) {
  return String(value == null ? '' : value)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;')
}

function isIosDevice () {
  return typeof navigator !== 'undefined' && !!(navigator.userAgent.match(/(iPod|iPhone|iPad)/g) && navigator.userAgent.match(/AppleWebKit/g))
}

function isPrintableKeyCode (keyCode) {
  return (
    (keyCode > 47 && keyCode < 58) || // number keys
    keyCode === 32 || keyCode === 8 || // spacebar or backspace
    (keyCode > 64 && keyCode < 91) || // letter keys
    (keyCode > 95 && keyCode < 112) || // numpad keys
    (keyCode > 185 && keyCode < 193) || // ;=,-./` (in order)
    (keyCode > 218 && keyCode < 223) // [\]' (in order)
  )
}

// Preact does not implement onChange on inputs, but React does.
function onChangeCrossLibrary (handler) {
  if (IS_PREACT) { return { onInput: handler } }
  if (IS_REACT) { return { onChange: handler } }
}

export default class Autocomplete extends Component {
  static defaultProps = {
    autoselect: false,
    cssNamespace: 'autocomplete',
    defaultValue: '',
    displayMenu: 'inline',
    minLength: 0,
    name: 'input-autocomplete',
    placeholder: '',
    onConfirm: () => {},
    confirmOnBlur: true,
    showNoOptionsFound: true,
    showAllValues: false,
    required: false,
    multiple: false,
    selectElement: null,
    maxSelected: null,
    tMultipleSelected: (entry) => `已选择 ${entry.label}（${entry.value}）`,
    tMultipleRemoved: (entry) => `已移除 ${entry.label}（${entry.value}）`,
    tMultipleAlreadySelected: (entry) => `${entry.label}（${entry.value}）已在已选条目中`,
    tMultipleLimit: (maxSelected) => `最多只能选择 ${maxSelected} 项，请先移除一项`,
    tMultipleRequired: () => '请至少选择一个选项',
    tMultipleRemoveLabel: (entry) => `移除 ${entry.label}（${entry.value}）`,
    tNoResults: () => 'No results found',
    tAssistiveHint: () => 'When autocomplete results are available use up and down arrows to review and enter to select.  Touch device users, explore by touch or with swipe gestures.',
    dropdownArrow: DropdownArrowDown,
    menuAttributes: {},
    inputClasses: null,
    hintClasses: null,
    menuClasses: null
  }

  elementReferences = {}

  constructor (props) {
    super(props)

    this.actionSeq = 0

    this.state = {
      focused: null,
      hovered: null,
      menuOpen: false,
      options: props.defaultValue ? [props.defaultValue] : [],
      query: props.defaultValue,
      validChoiceMade: false,
      selected: null,
      ariaHint: true,
      // Multiple mode: the confirmed entries (identity = native option).
      selectedEntries: props.multiple ? readEntriesFromSelect(props.selectElement) : [],
      // Immediate, separately-announced add/remove/limit feedback.
      actionMessage: ''
    }

    this.handleComponentBlur = this.handleComponentBlur.bind(this)
    this.handleKeyDown = this.handleKeyDown.bind(this)
    this.handleUpArrow = this.handleUpArrow.bind(this)
    this.handleDownArrow = this.handleDownArrow.bind(this)
    this.handleEnter = this.handleEnter.bind(this)
    this.handleBackspace = this.handleBackspace.bind(this)
    this.handlePrintableKey = this.handlePrintableKey.bind(this)

    this.handleListMouseLeave = this.handleListMouseLeave.bind(this)

    this.handleOptionBlur = this.handleOptionBlur.bind(this)
    this.handleOptionClick = this.handleOptionClick.bind(this)
    this.handleOptionFocus = this.handleOptionFocus.bind(this)
    this.handleOptionMouseDown = this.handleOptionMouseDown.bind(this)
    this.handleOptionMouseEnter = this.handleOptionMouseEnter.bind(this)

    this.handleInputBlur = this.handleInputBlur.bind(this)
    this.handleInputChange = this.handleInputChange.bind(this)
    this.handleInputClick = this.handleInputClick.bind(this)
    this.handleInputFocus = this.handleInputFocus.bind(this)

    this.handleRemoveEntry = this.handleRemoveEntry.bind(this)
    this.handleFormReset = this.handleFormReset.bind(this)
    this.handleFormInvalid = this.handleFormInvalid.bind(this)

    this.pollInputElement = this.pollInputElement.bind(this)
    this.getDirectInputChanges = this.getDirectInputChanges.bind(this)
  }

  isQueryAnOption (query, options) {
    return options.map(entry => this.templateInputValue(entry).toLowerCase()).indexOf(query.toLowerCase()) !== -1
  }

  componentDidMount () {
    this.pollInputElement()
    if (this.props.multiple) {
      this.attachMultipleFormListeners()
      this.syncMultipleValidity(this.state.selectedEntries)
    }
  }

  componentWillUnmount () {
    clearTimeout(this.$pollInput)
    if (this.$resetSyncTimer) {
      clearTimeout(this.$resetSyncTimer)
      this.$resetSyncTimer = null
    }
    this.detachMultipleFormListeners()
  }

  // --- Multiple (select[multiple]) mode -----------------------------------

  candidateLabel (candidate) {
    if (candidate == null) return ''
    if (typeof candidate === 'object') return candidate.label || ''
    return String(candidate)
  }

  resolveMaxSelected () {
    const { maxSelected } = this.props
    if (maxSelected === undefined || maxSelected === null || maxSelected === '') return null
    const parsed = Number(maxSelected)
    return Number.isInteger(parsed) && parsed > 0 ? parsed : null
  }

  focusSearchInput () {
    const inputElement = this.elementReferences[-1]
    if (inputElement && typeof inputElement.focus === 'function') {
      inputElement.focus()
    }
  }

  attachMultipleFormListeners () {
    const form = this.props.selectElement && this.props.selectElement.form
    if (!form) return
    this.$multipleForm = form
    form.addEventListener('reset', this.handleFormReset)
    // invalid events do not bubble, but a capture listener on the form still
    // receives them from its controls; route validation failure to the input.
    form.addEventListener('invalid', this.handleFormInvalid, true)
  }

  detachMultipleFormListeners () {
    const form = this.$multipleForm || (this.props.selectElement && this.props.selectElement.form)
    if (!form) return
    form.removeEventListener('reset', this.handleFormReset)
    form.removeEventListener('invalid', this.handleFormInvalid, true)
    this.$multipleForm = null
  }

  dispatchSelectEvent (select, type) {
    const view = (select.ownerDocument && select.ownerDocument.defaultView) || (typeof globalThis !== 'undefined' ? globalThis : null)
    const EventConstructor = (view && view.Event) || (typeof Event !== 'undefined' ? Event : null)
    if (!EventConstructor) return
    select.dispatchEvent(new EventConstructor(type, { bubbles: true, cancelable: false }))
  }

  // The search input mirrors the native select's required constraint but is
  // valid exactly when the confirmed set is non-empty. The input's own value
  // is the transient query, so the constraint is expressed with
  // setCustomValidity rather than the `required` attribute (which would treat
  // the cleared query box as missing even after choices were confirmed).
  syncMultipleValidity (entries) {
    const inputElement = this.elementReferences[-1]
    const select = this.props.selectElement
    if (!inputElement || typeof inputElement.setCustomValidity !== 'function') return
    const required = !!(this.props.required || (select && select.required))
    const confirmed = entries || this.state.selectedEntries
    if (required && confirmed.length === 0) {
      inputElement.setCustomValidity(this.props.tMultipleRequired())
    } else {
      inputElement.setCustomValidity('')
    }
  }

  handleFormInvalid (event) {
    if (!this.props.multiple) return
    const inputElement = this.elementReferences[-1]
    const select = this.props.selectElement
    if (!inputElement) return
    if (event.target === inputElement || event.target === select) {
      if (typeof document !== 'undefined' && document.activeElement !== inputElement) {
        this.focusSearchInput()
      }
    }
  }

  // Run after the native reset default action has restored the options'
  // selectedness; never emit input/change/onConfirm for a reset.
  handleFormReset (event) {
    if (!this.props.multiple) return
    const resetEvent = event
    if (this.$resetSyncTimer) clearTimeout(this.$resetSyncTimer)
    this.$resetSyncTimer = setTimeout(() => {
      this.$resetSyncTimer = null
      // A reset whose default action was prevented must leave everything as-is.
      if (resetEvent && resetEvent.defaultPrevented) return
      this.restoreMultipleFromDefaults()
    }, 0)
  }

  restoreMultipleFromDefaults () {
    const select = this.props.selectElement
    if (!select) return
    // Re-read the live DOM's defaultSelected at reset time instead of reusing
    // the entries captured at mount. The native reset default action has just
    // run; re-applying the same default selectedness is idempotent (and keeps
    // the select consistent in runtimes where the reset loop is incomplete).
    // This never dispatches input/change and never calls onConfirm: a reset
    // is not a user modification.
    const entries = []
    for (let optionIndex = 0; optionIndex < select.options.length; optionIndex += 1) {
      const option = select.options[optionIndex]
      const isDefaultSelected = option.defaultSelected
      // Assign through the IDL setter (not just the internal flag) so the
      // control's selectedness views stay consistent after the native reset;
      // assigning the same value in a real browser is a no-op and never fires
      // input/change.
      option.selected = isDefaultSelected
      if (isDefaultSelected) {
        entries.push(candidateFromOption(option, optionIndex))
      }
    }
    entries.sort((a, b) => a.optionIndex - b.optionIndex)
    this.setState({
      selectedEntries: entries,
      actionMessage: '',
      query: '',
      options: [],
      menuOpen: false,
      selected: -1,
      hovered: null,
      focused: -1
    })
    this.syncMultipleValidity(entries)
    this.focusSearchInput()
  }

  buildActionMessage (action) {
    this.actionSeq += 1
    let text = ''
    if (action.type === 'add') {
      text = this.props.tMultipleSelected(action.entry)
    } else if (action.type === 'remove') {
      text = this.props.tMultipleRemoved(action.entry)
    } else if (action.type === 'already') {
      text = this.props.tMultipleAlreadySelected(action.entry)
    } else if (action.type === 'limit') {
      text = this.props.tMultipleLimit(action.maxSelected)
    }
    return { seq: this.actionSeq, text }
  }

  // Single commit point for real add/remove changes: update the native select
  // first, then emit one bubbling input and one bubbling change, then notify
  // the business callback with an independent value array in native order.
  commitMultipleSelection (nextEntries, action, extraState) {
    const select = this.props.selectElement
    let selectChanged = false
    if (select) {
      const chosenKeys = new Set(nextEntries.map(entry => entry.key))
      for (let optionIndex = 0; optionIndex < select.options.length; optionIndex += 1) {
        const option = select.options[optionIndex]
        const shouldSelect = chosenKeys.has(optionKey(optionIndex))
        if (option.selected !== shouldSelect) {
          option.selected = shouldSelect
          selectChanged = true
        }
      }
    }

    if (select && selectChanged) {
      this.dispatchSelectEvent(select, 'input')
      this.dispatchSelectEvent(select, 'change')
    }

    const values = select
      ? [].map.call(select.selectedOptions, option => option.value)
      : nextEntries.map(entry => entry.value)

    if (selectChanged) {
      // Fresh array: business callbacks may keep or mutate it safely.
      this.props.onConfirm(values.slice())
    }

    this.syncMultipleValidity(nextEntries)

    this.setState({
      selectedEntries: nextEntries,
      actionMessage: this.buildActionMessage(action),
      ...(extraState || {})
    })

    return selectChanged
  }

  confirmMultipleCandidate (candidate) {
    if (!candidate || candidate.disabled) return

    const entries = this.state.selectedEntries

    // Identity is the option, so an already-confirmed candidate is a no-op:
    // no duplicate chip/selection and no repeated events or onConfirm.
    if (entries.some(entry => entry.key === candidate.key)) {
      this.setState({
        query: '',
        options: [],
        menuOpen: false,
        selected: -1,
        hovered: null,
        actionMessage: this.buildActionMessage({ type: 'already', entry: candidate })
      })
      this.focusSearchInput()
      return
    }

    const maxSelected = this.resolveMaxSelected()
    if (maxSelected !== null && entries.length >= maxSelected) {
      // The cap only blocks new additions; the confirmed set stays untouched.
      this.setState({
        query: '',
        options: [],
        menuOpen: false,
        selected: -1,
        hovered: null,
        actionMessage: this.buildActionMessage({ type: 'limit', maxSelected })
      })
      this.focusSearchInput()
      return
    }

    const nextEntries = entries.concat(candidate)
    nextEntries.sort((a, b) => a.optionIndex - b.optionIndex)

    this.commitMultipleSelection(nextEntries, { type: 'add', entry: candidate }, {
      query: '',
      options: [],
      menuOpen: false,
      selected: -1,
      hovered: null
    })
    this.focusSearchInput()
  }

  handleRemoveEntry (event, key) {
    const entry = this.state.selectedEntries.find(candidate => candidate.key === key)
    // Disabled options (including those inside a disabled optgroup) that were
    // selected initially are shown but can never be removed from the control.
    if (!entry || entry.disabled) return

    const nextEntries = this.state.selectedEntries.filter(candidate => candidate.key !== key)
    this.commitMultipleSelection(nextEntries, { type: 'remove', entry })
    this.focusSearchInput()
  }

  handleBackspace (event) {
    if (!this.props.multiple) return false
    const inputElement = this.elementReferences[-1]
    if (event.target !== inputElement) return false
    // While the query is non-empty Backspace only edits the query.
    if (this.state.query.length > 0) return false

    let removable = null
    for (let i = this.state.selectedEntries.length - 1; i >= 0; i -= 1) {
      if (!this.state.selectedEntries[i].disabled) {
        removable = this.state.selectedEntries[i]
        break
      }
    }
    if (!removable) return false

    event.preventDefault()
    this.handleRemoveEntry(null, removable.key)
    return true
  }

  moveMultipleSelection (event, direction) {
    event.preventDefault()
    const { menuOpen, options, selected } = this.state
    if (!menuOpen || options.length === 0) {
      if (direction === 1) {
        this.openMultipleMenu()
      }
      return
    }

    const current = selected === null || selected === undefined ? -1 : selected
    let next = current
    let targetIndex = -1
    for (let steps = 0; steps < options.length; steps += 1) {
      next += direction
      if (next < 0 || next >= options.length) break
      if (!options[next].disabled) {
        targetIndex = next
        break
      }
    }
    if (targetIndex >= 0 && targetIndex !== current) {
      this.handleOptionFocus(targetIndex)
    }
  }

  openMultipleMenu () {
    const { source } = this.props
    source(this.state.query, (options) => {
      const firstEnabled = options.findIndex(option => !option.disabled)
      const autoselect = this.hasAutoselect()
      this.setState({
        menuOpen: options.length > 0,
        options,
        selected: (autoselect && options.length > 0 && firstEnabled >= 0) ? firstEnabled : -1
      })
    })
  }

  // Applications like Dragon NaturallySpeaking will modify the
  // `input` field by directly changing its `.value`. These events
  // don't trigger our JavaScript event listeners, so we need to poll
  // to handle when and if they occur.
  pollInputElement () {
    this.getDirectInputChanges()
    this.$pollInput = setTimeout(() => {
      this.pollInputElement()
    }, 100)
  }

  getDirectInputChanges () {
    const inputReference = this.elementReferences[-1]
    const queryHasChanged = inputReference && inputReference.value !== this.state.query

    if (queryHasChanged) {
      this.handleInputChange({ target: { value: inputReference.value } })
    }
  }

  componentDidUpdate (prevProps, prevState) {
    const { focused } = this.state
    const componentLostFocus = focused === null
    const focusedChanged = prevState.focused !== focused
    const focusDifferentElement = focusedChanged && !componentLostFocus
    if (focusDifferentElement) {
      this.elementReferences[focused].focus()
    }
    const focusedInput = focused === -1
    const componentGainedFocus = focusedChanged && prevState.focused === null
    const selectAllText = focusedInput && componentGainedFocus
    if (selectAllText) {
      const inputElement = this.elementReferences[focused]
      inputElement.setSelectionRange(0, inputElement.value.length)
    }
  }

  hasAutoselect () {
    return isIosDevice() ? false : this.props.autoselect
  }

  // This template is used when converting from a state.options object into a state.query.
  templateInputValue (value) {
    const inputValueTemplate = this.props.templates && this.props.templates.inputValue
    if (inputValueTemplate) return inputValueTemplate(value)
    // Multiple-mode candidates are identity descriptors carrying a label.
    if (value && typeof value === 'object') return value.label || ''
    return value
  }

  // This template is used when displaying results / suggestions.
  templateSuggestion (value) {
    const suggestionTemplate = this.props.templates && this.props.templates.suggestion
    return suggestionTemplate ? suggestionTemplate(value) : value
  }

  handleComponentBlur (newState) {
    if (this.props.multiple) {
      // In multiple mode the query is only a search string. Blurring must
      // never confirm the highlighted candidate or promote the typed text.
      this.setState({
        focused: null,
        menuOpen: false,
        selected: null
      })
      return
    }

    const { options, query, selected } = this.state
    let newQuery
    if (this.props.confirmOnBlur) {
      newQuery = newState.query || query
      this.props.onConfirm(options[selected])
    } else {
      newQuery = query
    }
    this.setState({
      focused: null,
      menuOpen: newState.menuOpen || false,
      query: newQuery,
      selected: null,
      validChoiceMade: this.isQueryAnOption(newQuery, options)
    })
  }

  handleListMouseLeave (event) {
    this.setState({
      hovered: null
    })
  }

  handleOptionBlur (event, index) {
    const { focused, menuOpen, options, selected } = this.state
    const focusingOutsideComponent = event.relatedTarget === null
    const focusingInput = event.relatedTarget === this.elementReferences[-1]
    const focusingAnotherOption = focused !== index && focused !== -1
    const blurComponent = (!focusingAnotherOption && focusingOutsideComponent) || !(focusingAnotherOption || focusingInput)
    if (blurComponent) {
      const keepMenuOpen = menuOpen && isIosDevice()
      this.handleComponentBlur({
        menuOpen: keepMenuOpen,
        query: this.templateInputValue(options[selected])
      })
    }
  }

  handleInputBlur (event) {
    if (this.props.multiple) {
      const focusingAnOption = this.state.focused !== -1
      if (!focusingAnOption) {
        this.handleComponentBlur({})
      }
      return
    }
    const { focused, menuOpen, options, query, selected } = this.state
    const focusingAnOption = focused !== -1
    if (!focusingAnOption) {
      const keepMenuOpen = menuOpen && isIosDevice()
      const newQuery = isIosDevice() ? query : this.templateInputValue(options[selected])
      this.handleComponentBlur({
        menuOpen: keepMenuOpen,
        query: newQuery
      })
    }
  }

  handleInputChange (event) {
    const { minLength, source, showAllValues } = this.props
    const autoselect = this.hasAutoselect()
    const query = event.target.value
    const queryEmpty = query.length === 0
    const queryChanged = this.state.query !== query
    const queryLongEnough = query.length >= minLength

    this.setState({
      query,
      ariaHint: queryEmpty
    })

    const searchForOptions = showAllValues || (!queryEmpty && queryChanged && queryLongEnough)
    if (searchForOptions) {
      source(query, (options) => {
        const optionsAvailable = options.length > 0
        if (this.props.multiple) {
          const firstEnabled = options.findIndex(option => !option.disabled)
          this.setState({
            menuOpen: optionsAvailable,
            options,
            selected: (autoselect && optionsAvailable && firstEnabled >= 0) ? firstEnabled : -1,
            validChoiceMade: false
          })
          return
        }
        this.setState({
          menuOpen: optionsAvailable,
          options,
          selected: (autoselect && optionsAvailable) ? 0 : -1,
          validChoiceMade: false
        })
      })
    } else if (queryEmpty || !queryLongEnough) {
      this.setState({
        menuOpen: false,
        options: []
      })
    }
  }

  handleInputClick (event) {
    this.handleInputChange(event)
  }

  handleInputFocus (event) {
    const { query, validChoiceMade, options } = this.state
    const { minLength } = this.props
    const shouldReopenMenu = !validChoiceMade && query.length >= minLength && options.length > 0

    if (shouldReopenMenu) {
      this.setState(({ menuOpen }) => ({ focused: -1, menuOpen: shouldReopenMenu || menuOpen, selected: -1 }))
    } else {
      this.setState({ focused: -1 })
    }
  }

  handleOptionFocus (index) {
    this.setState({
      focused: index,
      hovered: null,
      selected: index
    })
  }

  handleOptionMouseEnter (event, index) {
    // iOS Safari prevents click event if mouseenter adds hover background colour
    // See: https://developer.apple.com/library/archive/documentation/AppleApplications/Reference/SafariWebContent/HandlingEvents/HandlingEvents.html#//apple_ref/doc/uid/TP40006511-SW4
    if (!isIosDevice()) {
      this.setState({
        hovered: index
      })
    }
  }

  handleOptionClick (event, index) {
    const selectedOption = this.state.options[index]
    if (this.props.multiple) {
      this.confirmMultipleCandidate(selectedOption)
      return
    }
    const newQuery = this.templateInputValue(selectedOption)
    this.props.onConfirm(selectedOption)
    this.setState({
      focused: -1,
      hovered: null,
      menuOpen: false,
      query: newQuery,
      selected: -1,
      validChoiceMade: true
    })
    this.forceUpdate()
  }

  handleOptionMouseDown (event) {
    // Safari triggers focusOut before click, but if you
    // preventDefault on mouseDown, you can stop that from happening.
    // If this is removed, clicking on an option in Safari will trigger
    // `handleOptionBlur`, which closes the menu, and the click will
    // trigger on the element underneath instead.
    // See: http://stackoverflow.com/questions/7621711/how-to-prevent-blur-running-when-clicking-a-link-in-jquery
    event.preventDefault()
  }

  handleUpArrow (event) {
    if (this.props.multiple) {
      this.moveMultipleSelection(event, -1)
      return
    }
    event.preventDefault()
    const { menuOpen, selected } = this.state
    const isNotAtTop = selected !== -1
    const allowMoveUp = isNotAtTop && menuOpen
    if (allowMoveUp) {
      this.handleOptionFocus(selected - 1)
    }
  }

  handleDownArrow (event) {
    if (this.props.multiple) {
      this.moveMultipleSelection(event, 1)
      return
    }
    event.preventDefault()
    // if not open, open
    if (this.props.showAllValues && this.state.menuOpen === false) {
      event.preventDefault()
      this.props.source('', (options) => {
        this.setState({
          menuOpen: true,
          options,
          selected: 0,
          focused: 0,
          hovered: null
        })
      })
    } else if (this.state.menuOpen === true) {
      const { menuOpen, options, selected } = this.state
      const isNotAtBottom = selected !== options.length - 1
      const allowMoveDown = isNotAtBottom && menuOpen
      if (allowMoveDown) {
        this.handleOptionFocus(selected + 1)
      }
    }
  }

  handleSpace (event) {
    if (this.props.multiple) {
      // Space only confirms a highlighted menu option. When the event targets
      // the search input (types a space) or a chip remove button (activates
      // the button), leave the default behaviour untouched.
      const target = event.target
      const targetIsOption = target && target.getAttribute && target.getAttribute('role') === 'option'
      if (targetIsOption) {
        event.preventDefault()
        this.handleOptionClick(event, this.state.focused)
      }
      return
    }
    // if not open, open
    if (this.props.showAllValues && this.state.menuOpen === false && this.state.query === '') {
      event.preventDefault()
      this.props.source('', (options) => {
        this.setState({
          menuOpen: true,
          options
        })
      })
    }
    const focusIsOnOption = this.state.focused !== -1
    if (focusIsOnOption) {
      event.preventDefault()
      this.handleOptionClick(event, this.state.focused)
    }
  }

  handleEnter (event) {
    if (this.props.multiple) {
      const inputElement = this.elementReferences[-1]
      if (event.target === inputElement) {
        // Enter in the search field confirms a candidate; it must never
        // trigger implicit form submission as a side effect.
        event.preventDefault()
      }
      if (this.state.menuOpen) {
        const index = this.state.selected
        const candidate = index >= 0 ? this.state.options[index] : null
        if (candidate && !candidate.disabled) {
          event.preventDefault()
          this.confirmMultipleCandidate(candidate)
        }
      }
      return
    }
    if (this.state.menuOpen) {
      event.preventDefault()
      const hasSelectedOption = this.state.selected >= 0
      if (hasSelectedOption) {
        this.handleOptionClick(event, this.state.selected)
      }
    }
  }

  handlePrintableKey (event) {
    const inputElement = this.elementReferences[-1]
    const eventIsOnInput = event.target === inputElement
    if (!eventIsOnInput) {
      // FIXME: This would be better if it was in componentDidUpdate,
      // but using setState to trigger that seems to not work correctly
      // in preact@8.1.0.
      inputElement.focus()
    }
  }

  handleKeyDown (event) {
    switch (keyCodes[event.keyCode]) {
      case 'up':
        this.handleUpArrow(event)
        break
      case 'down':
        this.handleDownArrow(event)
        break
      case 'backspace':
        if (!this.handleBackspace(event)) {
          this.handlePrintableKey(event)
        }
        break
      case 'space':
        this.handleSpace(event)
        break
      case 'enter':
        this.handleEnter(event)
        break
      case 'escape':
        this.handleComponentBlur({
          query: this.state.query
        })
        break
      default:
        if (isPrintableKeyCode(event.keyCode)) {
          this.handlePrintableKey(event)
        }
        break
    }
  }

  render () {
    const {
      cssNamespace,
      displayMenu,
      id,
      minLength,
      name,
      placeholder,
      required,
      showAllValues,
      multiple,
      tMultipleRemoveLabel,
      tNoResults,
      tStatusQueryTooShort,
      tStatusNoResults,
      tStatusSelectedOption,
      tStatusResults,
      tAssistiveHint,
      dropdownArrow: dropdownArrowFactory,
      menuAttributes,
      inputClasses,
      hintClasses,
      menuClasses
    } = this.props
    const { focused, hovered, menuOpen, options, query, selected, ariaHint, validChoiceMade, selectedEntries, actionMessage } = this.state
    const autoselect = this.hasAutoselect()
    const actionState = actionMessage && typeof actionMessage === 'object' ? actionMessage : { seq: 0, text: '' }

    const inputFocused = focused === -1
    const noOptionsAvailable = options.length === 0
    const queryNotEmpty = query.length !== 0
    const queryLongEnough = query.length >= minLength
    const showNoOptionsFound = this.props.showNoOptionsFound &&
      inputFocused && noOptionsAvailable && queryNotEmpty && queryLongEnough

    const wrapperClassName = `${cssNamespace}__wrapper`
    const visuallyHiddenClassName = `${cssNamespace}__visually-hidden`
    const statusClassName = `${cssNamespace}__status`
    const dropdownArrowClassName = `${cssNamespace}__dropdown-arrow-down`
    const optionFocused = focused !== -1 && focused !== null

    const optionClassName = `${cssNamespace}__option`

    const hintClassName = `${cssNamespace}__hint`
    const selectedOptionText = this.templateInputValue(options[selected])
    const optionBeginsWithQuery = selectedOptionText &&
      selectedOptionText.toLowerCase().indexOf(query.toLowerCase()) === 0
    const hintValue = (optionBeginsWithQuery && autoselect)
      ? query + selectedOptionText.substr(query.length)
      : ''

    const assistiveHintID = id + '__assistiveHint'
    const ariaProps = {
      'aria-describedby': ariaHint ? assistiveHintID : null,
      'aria-expanded': menuOpen ? 'true' : 'false',
      'aria-activedescendant': optionFocused ? `${id}__option--${focused}` : null,
      'aria-controls': `${id}__listbox`,
      'aria-autocomplete': (this.hasAutoselect()) ? 'both' : 'list'
    }

    let dropdownArrow

    // we only need a dropdown arrow if showAllValues is set to a truthy value
    if (showAllValues) {
      dropdownArrow = dropdownArrowFactory({ className: dropdownArrowClassName })

      // if the factory returns a string we'll render this as HTML (usage w/o (P)React)
      if (typeof dropdownArrow === 'string') {
        dropdownArrow = <div className={`${cssNamespace}__dropdown-arrow-down-wrapper`} dangerouslySetInnerHTML={{ __html: dropdownArrow }} />
      }
    }

    const inputClassName = `${cssNamespace}__input`
    const inputClassList = [
      inputClassName,
      this.props.showAllValues ? `${inputClassName}--show-all-values` : `${inputClassName}--default`
    ]

    const componentIsFocused = focused !== null
    if (componentIsFocused) {
      inputClassList.push(`${inputClassName}--focused`)
    }

    if (inputClasses) {
      inputClassList.push(inputClasses)
    }

    const menuClassName = `${cssNamespace}__menu`
    const menuModifierDisplayMenu = `${menuClassName}--${displayMenu}`
    const menuIsVisible = menuOpen || showNoOptionsFound
    const menuModifierVisibility = `${menuClassName}--${(menuIsVisible) ? 'visible' : 'hidden'}`

    const menuClassList = [
      menuClassName,
      menuModifierDisplayMenu,
      menuModifierVisibility
    ]

    if (menuClasses) {
      menuClassList.push(menuClasses)
    }

    if (menuAttributes?.class || menuAttributes?.className) {
      menuClassList.push(menuAttributes?.class || menuAttributes?.className)
    }

    const computedMenuAttributes = {
      // set aria-labelledby first so that users can override it with menuAttributes
      'aria-labelledby': id,
      // Copy the attributes passed as props
      ...menuAttributes,
      // And add the values computed for the autocomplete
      id: `${id}__listbox`,
      role: 'listbox',
      'aria-multiselectable': multiple ? 'true' : null,
      className: menuClassList.join(' '),
      onMouseLeave: this.handleListMouseLeave
    }

    // Preact would override our computed `className`
    // with the `class` from the `menuAttributes` so
    // we need to clean it up from the computed attributes
    delete computedMenuAttributes.class

    return (
      <div className={wrapperClassName} onKeyDown={this.handleKeyDown}>
        <Status
          id={id}
          length={options.length}
          queryLength={query.length}
          minQueryLength={minLength}
          selectedOption={multiple ? this.candidateLabel(options[selected]) : this.templateInputValue(options[selected])}
          selectedOptionIndex={selected}
          validChoiceMade={validChoiceMade}
          isInFocus={this.state.focused !== null}
          actionMessage={actionState.text}
          actionSeq={actionState.seq}
          tQueryTooShort={tStatusQueryTooShort}
          tNoResults={tStatusNoResults}
          tSelectedOption={tStatusSelectedOption}
          tResults={tStatusResults}
          className={`${statusClassName} ${visuallyHiddenClassName}`}
        />

        {multiple && selectedEntries.length > 0 && (
          <ul className={`${cssNamespace}__selected`} role='list' aria-label='已选择的条目'>
            {selectedEntries.map((entry) => {
              const chipClassName = [
                `${cssNamespace}__selected-item`,
                entry.disabled ? `${cssNamespace}__selected-item--locked` : ''
              ].filter(Boolean).join(' ')
              return (
                <li
                  className={chipClassName}
                  data-option-index={entry.optionIndex}
                  data-value={entry.value}
                  key={entry.key}
                >
                  <span className={`${cssNamespace}__selected-label`}>{entry.label}</span>
                  {entry.disabled ? (
                    <span
                      className={`${cssNamespace}__selected-locked`}
                      title='该选项已被禁用，不能移除'
                      aria-label='该选项已被禁用，不能移除'
                    >已禁用</span>
                  ) : (
                    <button
                      type='button'
                      className={`${cssNamespace}__selected-remove`}
                      aria-label={tMultipleRemoveLabel(entry)}
                      data-option-index={entry.optionIndex}
                      data-value={entry.value}
                      onClick={(event) => this.handleRemoveEntry(event, entry.key)}
                    >
                      <span aria-hidden='true'>×</span>
                    </button>
                  )}
                </li>
              )
            })}
          </ul>
        )}

        {hintValue && (
          <span><input className={[hintClassName, hintClasses === null ? inputClasses : hintClasses].filter(Boolean).join(' ')} readonly tabIndex='-1' value={hintValue} /></span>
        )}

        <input
          {...ariaProps}
          autoComplete='off'
          className={inputClassList.join(' ')}
          id={id}
          onClick={this.handleInputClick}
          onBlur={this.handleInputBlur}
          {...onChangeCrossLibrary(this.handleInputChange)}
          onFocus={this.handleInputFocus}
          name={name}
          placeholder={placeholder}
          ref={(inputElement) => { this.elementReferences[-1] = inputElement }}
          type='text'
          role='combobox'
          required={multiple ? false : required}
          aria-required={multiple ? (!!(this.props.required || (this.props.selectElement && this.props.selectElement.required)) ? 'true' : null) : null}
          value={query}
        />

        {dropdownArrow}

        <ul {...computedMenuAttributes}>
          {options.map((option, index) => {
            const showFocused = focused === -1 ? selected === index : focused === index
            const optionModifierFocused = showFocused && hovered === null ? ` ${optionClassName}--focused` : ''
            const optionModifierOdd = (index % 2) ? ` ${optionClassName}--odd` : ''
            const optionDisabled = multiple && !!option.disabled
            const optionChosen = multiple && selectedEntries.some(entry => entry.key === option.key)
            const optionModifierDisabled = optionDisabled ? ` ${optionClassName}--disabled` : ''
            const optionModifierChosen = optionChosen ? ` ${optionClassName}--chosen` : ''
            const iosPosinsetHtml = (isIosDevice())
              ? `<span id=${id}__option-suffix--${index} class="${visuallyHiddenClassName}" ` +
                'style="border:0;clip:rect(0 0 0 0);height:1px;margin-bottom:-1px;margin-right:-1px;overflow:hidden;' +
                'padding:0;position:absolute;white-space:nowrap;width:1px">' +
              ` ${index + 1} of ${options.length}</span>`
              : ''
            const optionHtml = multiple
              ? escapeHtml(this.candidateLabel(option)) + iosPosinsetHtml
              : this.templateSuggestion(option) + iosPosinsetHtml

            return (
              <li
                aria-selected={focused === index ? 'true' : 'false'}
                aria-disabled={optionDisabled ? 'true' : null}
                className={`${optionClassName}${optionModifierFocused}${optionModifierOdd}${optionModifierDisabled}${optionModifierChosen}`}
                dangerouslySetInnerHTML={{ __html: optionHtml }}
                id={`${id}__option--${index}`}
                key={index}
                data-value={option.value}
                onBlur={(event) => this.handleOptionBlur(event, index)}
                onClick={(event) => this.handleOptionClick(event, index)}
                onMouseDown={this.handleOptionMouseDown}
                onMouseEnter={(event) => this.handleOptionMouseEnter(event, index)}
                ref={(optionEl) => { this.elementReferences[index] = optionEl }}
                role='option'
                tabIndex='-1'
                aria-posinset={index + 1}
                aria-setsize={options.length}
              />
            )
          })}

          {showNoOptionsFound && (
            <li className={`${optionClassName} ${optionClassName}--no-results`} role='option' aria-disabled='true'>{tNoResults()}</li>
          )}
        </ul>

        <span id={assistiveHintID} style={{ display: 'none' }}>{tAssistiveHint()}</span>

      </div>
    )
  }
}
