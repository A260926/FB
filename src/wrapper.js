import { createElement, render } from 'preact' /** @jsx createElement */
import Autocomplete from './autocomplete'

function accessibleAutocomplete (options) {
  if (!options.element) { throw new Error('element is not defined') }
  if (!options.id) { throw new Error('id is not defined') }
  if (!options.source) { throw new Error('source is not defined') }
  if (Array.isArray(options.source)) {
    options.source = createSimpleEngine(options.source)
  }
  render(<Autocomplete {...options} />, options.element)
}

const createSimpleEngine = (values) => (query, syncResults) => {
  const matches = values.filter(r => r.toLowerCase().indexOf(query.toLowerCase()) !== -1)
  syncResults(matches)
}

// A candidate keeps its native <option> identity. Two options may share the
// same display text (for example two offices labelled "上海") while having
// different values; matching/deduping by text would merge distinct choices.
const optionIsDisabled = (option) => {
  if (option.disabled) return true
  const parent = option.parentElement
  return !!parent && parent.tagName === 'OPTGROUP' && parent.disabled
}

const createMultipleSelectSource = (selectElement) => (query, syncResults) => {
  const normalizedQuery = (query || '').toLowerCase()
  const candidates = []
  const options = selectElement.options
  for (let index = 0; index < options.length; index += 1) {
    const option = options[index]
    const label = option.textContent || option.innerText || ''
    // The query only filters the displayed candidates; it is never written
    // back to the select or submitted as a value.
    if (normalizedQuery && label.toLowerCase().indexOf(normalizedQuery) === -1) {
      continue
    }
    candidates.push({
      key: `option-${index}`,
      optionIndex: index,
      value: option.value,
      label,
      disabled: optionIsDisabled(option)
    })
  }
  // Candidates keep the native option order.
  syncResults(candidates)
}

function configureMultipleSelect (configurationOptions, selectElement) {
  configurationOptions.multiple = true
  configurationOptions.selectElement = selectElement

  // maxSelected is an optional positive integer; a data-max-selected
  // attribute on the native select is accepted as a declarative default.
  if (configurationOptions.maxSelected === undefined) {
    const attributeValue = selectElement.getAttribute('data-max-selected')
    if (attributeValue !== null) {
      const parsed = Number.parseInt(attributeValue, 10)
      if (Number.isInteger(parsed) && parsed > 0) {
        configurationOptions.maxSelected = parsed
      }
    }
  } else {
    const parsed = Number(configurationOptions.maxSelected)
    if (!Number.isInteger(parsed) || parsed <= 0) {
      delete configurationOptions.maxSelected
    } else {
      configurationOptions.maxSelected = parsed
    }
  }

  if (!configurationOptions.source) {
    configurationOptions.source = createMultipleSelectSource(selectElement)
  }

  // The search input must never be submitted under the select's name: the
  // native select alone owns the form field and its real values.
  configurationOptions.name = ''

  if (configurationOptions.id === undefined) {
    configurationOptions.id = selectElement.id === undefined ? '' : selectElement.id
  }
  if (configurationOptions.autoselect === undefined) {
    configurationOptions.autoselect = true
  }
}

accessibleAutocomplete.enhanceSelectElement = (configurationOptions) => {
  if (!configurationOptions.selectElement) { throw new Error('selectElement is not defined') }

  const selectElement = configurationOptions.selectElement
  const isMultiple = selectElement.multiple === true

  if (isMultiple) {
    configureMultipleSelect(configurationOptions, selectElement)
  } else {
    // Set defaults.
    if (!configurationOptions.source) {
      const availableOptions = [].filter.call(selectElement.options, option => (option.value || configurationOptions.preserveNullOptions))
      configurationOptions.source = availableOptions.map(option => option.textContent || option.innerText)
    }
    configurationOptions.onConfirm = configurationOptions.onConfirm || (query => {
      const requestedOption = [].filter.call(selectElement.options, option => (option.textContent || option.innerText) === query)[0]
      if (requestedOption) { requestedOption.selected = true }
    })

    if (selectElement.value || configurationOptions.defaultValue === undefined) {
      const option = selectElement.options[selectElement.options.selectedIndex]
      configurationOptions.defaultValue = option.textContent || option.innerText
    }

    if (configurationOptions.name === undefined) configurationOptions.name = ''
    if (configurationOptions.id === undefined) {
      if (selectElement.id === undefined) {
        configurationOptions.id = ''
      } else {
        configurationOptions.id = selectElement.id
      }
    }
    if (configurationOptions.autoselect === undefined) configurationOptions.autoselect = true
  }

  const element = document.createElement('div')

  selectElement.parentNode.insertBefore(element, selectElement)

  accessibleAutocomplete({
    ...configurationOptions,
    element
  })

  selectElement.style.display = 'none'
  selectElement.id = selectElement.id + '-select'
}

export default accessibleAutocomplete
