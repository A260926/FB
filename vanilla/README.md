# JavaScript Input Mask

**Note:** IE9 is not supported in this module.

## Getting started

First, install it.

```bash
npm i vanilla-text-mask --save
```

Then, use it as follows:

```html
<script
  type="text/javascript"
  src="./node_modules/vanilla-text-mask/dist/vanillaTextMask.js"></script>
<script type="text/javascript">
  var phoneMask = ['(', /[1-9]/, /\d/, /\d/, ')', ' ', /\d/, /\d/, /\d/, '-', /\d/, /\d/, /\d/, /\d/]

  // Assuming you have an input element in your HTML with the class .myInput
  var myInput = document.querySelector('.myInput')

  var maskedInputController = vanillaTextMask.maskInput({
    inputElement: myInput,
    mask: phoneMask
  })
  
  // Calling `vanillaTextMask.maskInput` adds event listeners to the input element. 
  // If you need to remove those event listeners, you can call
  maskedInputController.destroy()
</script>
```

## Documentation

As you can see in the code above, you are passing an object to `vanillaTextMask.maskInput(...)`.

The object takes `inputElement`, which is the `<input/>` element that you are masking. It also
accepts other values which are
[documented here](https://github.com/text-mask/text-mask/blob/master/componentDocumentation.md#readme).

### Grapheme mode (accented letters and emoji)

Pass `characterMode: 'grapheme'` to treat every mask slot as one extended grapheme cluster
(segmented with the platform `Intl.Segmenter` API). The regex slot sees the complete cluster,
and DOM/pipes/caret coordinates stay UTF-16 offsets snapped to cluster boundaries:

```js
maskInput({
  inputElement: myInput,
  characterMode: 'grapheme',
  mask: [/./u, '-', /./u, '-', /./u] // é-👩🏽‍💻-🇨🇳
})
```

The mask string literals and `placeholderChar` must each be exactly one cluster; invalid
configuration throws before the input is rewritten. Requires `Intl.Segmenter`
(Chrome/Edge 87+, Firefox 70+, Safari 14.1+, Node.js 16+). See the
[API documentation](../componentDocumentation.md#charactermode) and the runnable demo in
[`vanilla/example/grapheme.html`](example/grapheme.html).

## Example

To see an example of the code running, follow these steps:

1. Clone the repo, `git clone git@github.com:text-mask/text-mask.git`
1. `cd text-mask`
1. `npm install`
1. `npm run vanilla:dev`
1. Open [http://localhost:3000](http://localhost:3000)

The code of the example is in [`vanilla/example`](https://github.com/text-mask/text-mask/tree/master/vanilla/example).

A dependency-free grapheme demo (native ESM loading the source) is at
[`vanilla/example/grapheme.html`](example/grapheme.html). Serve the repository root with a static
server, e.g. `python3 -m http.server 8000`, and open
`http://localhost:8000/vanilla/example/grapheme.html`.

## Contributing

We would love some contributions! Check out [this document](https://github.com/text-mask/text-mask/blob/master/howToContribute.md#readme) to get started.
