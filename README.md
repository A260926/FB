# [iziToast](https://marcelodolza.github.io/iziToast/)
Elegant, responsive and lightweight notification plugin with no dependencies.

[https://marcelodolza.github.io/iziToast/](https://marcelodolza.github.io/iziToast/)

![cover](https://github.com/user-attachments/assets/48e0ae60-f50e-43ba-8837-5c6d7186b023)

[logo]: http://i.imgur.com/hCYIhep.png "Check icon"
[new]: http://i.imgur.com/41zuVDk.png "New label"
[bug]: http://i.imgur.com/92lu4ln.png "Bug label"

Fast | Responsive | Animated | Lightweight | Customizable | No dependencies | Retina
:-----: | :-----: | :-----: | :-----: | :-----: | :-----: | :-----: 
![alt text][logo] | ![alt text][logo] | ![alt text][logo] | ![alt text][logo] | ![alt text][logo] | ![alt text][logo] | ![alt text][logo]


___
- ### [Options](https://marcelodolza.github.io/iziToast/#Options)
- ### [Methods](https://marcelodolza.github.io/iziToast/#Methods)
- ### [Events](https://marcelodolza.github.io/iziToast/#Events)
- ### [Use](https://marcelodolza.github.io/iziToast/#Start)
___

#### Webpack
Dev command
```
yarn dev
```
Build command
```
yarn build
```
___

#### Modal layers (overlay toasts)

Toasts created with `overlay: true` join an explicit modal layer stack. The
stack coordinates the shared mask, `Escape`, backdrop clicks and focus
restoration against the **topmost layer that is still alive**:

- Closing a lower layer while a top layer is open never removes the top mask.
- `Escape` and backdrop clicks only act on the top layer's `closeOnEscape` /
  `overlayClose` settings.
- `Tab` / `Shift+Tab` cycle inside the top toast's live focusable controls;
  disabled controls and buttons added after opening are included.
- Focus is restored to the element that opened the layer; if that node was
  removed (or is otherwise unusable), the stack walks the focus trail and
  falls back to the first remaining focusable element, then `body`.
- Repeated `hide()` calls during the exit animation are idempotent:
  `onClosing` / `onClosed` and the `iziToast-closing` / `iziToast-closed`
  events fire once, and the layer is released from the stack after the
  animation timers finish.
- Toasts without `overlay` remain ordinary non-modal notifications and keep
  showing in parallel.

The stack is introspectable at runtime via `iziToast.modalStack`
(`depth()`, `top()`, `layers()`, `getFocusable()`).

#### Testing

The interaction guarantees above are covered by real-DOM (jsdom) tests that
dispatch genuine `click` / `KeyboardEvent` / `MouseEvent` events and assert
focus, DOM and callback state:

```
npm test            # baseline smoke + test/modal-stack.cjs
npm run test:modal  # modal stack suite only
```

The suite writes a machine-readable report to `modal-stack.evidence.json`.
The jsdom/esbuild tooling lives under `.runtime-baseline-tools/`.
___



#### [NPM](https://www.npmjs.com/package/izitoast)
```
npm install izitoast --save
```
#### Yarn
```
yarn add izitoast --save
```
#### Bower
```
bower install izitoast --save
```

#### Angular 2 ([NPM](https://www.npmjs.com/package/ng2-izitoast), [Github](https://github.com/plauzul/ng2-izitoast))

```
npm install ng2-izitoast --save
```

#### Vue 2 ([NPM](https://www.npmjs.com/package/vue-izitoast), [Github](https://github.com/arthurvasconcelos/vue-izitoast))

```
npm install vue-izitoast --save
yarn add vue-izitoast
```

#### [GEM](https://github.com/BadAllOff/iziToast-rails)
```
https://github.com/BadAllOff/iziToast-rails
```
