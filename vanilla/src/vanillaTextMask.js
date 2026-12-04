import createTextMaskInputElement from '../../core/src/createTextMaskInputElement.js'

// `textMaskConfig` is forwarded verbatim to the core controller, so every core
// option is available through the vanilla binding, including
// `characterMode: 'grapheme'`. In grapheme mode mask regex slots receive one
// complete extended grapheme cluster (via the platform Intl.Segmenter API);
// without `characterMode` (or with any other value) the binding behaves exactly
// as before, using UTF-16 code units.
export function maskInput(textMaskConfig) {
  const {inputElement} = textMaskConfig
  const textMaskInputElement = createTextMaskInputElement(textMaskConfig)
  const inputHandler = ({target: {value}}) => textMaskInputElement.update(value)

  inputElement.addEventListener('input', inputHandler)

  textMaskInputElement.update(inputElement.value)

  return {
    textMaskInputElement,

    destroy() {
      inputElement.removeEventListener('input', inputHandler)
    }
  }
}

export default maskInput
export {default as conformToMask} from '../../core/src/conformToMask.js'
