# react-modal

> Accessible modal dialog component for React.JS

We maintain that accessibility is a key component of any modern web application.  As such, we have created this modal in such a way that it fulfills the accessibility requirements of the modern web.  We seek to keep the focus on accessibility while providing a functional, capable modal component for general use.

## [Installation](#installation)

To install the stable version you can use [npm](https://npmjs.org/) or [yarn](https://yarnpkg.com):


    $ npm install react-modal
    $ yarn add react-modal
    
To install react-modal in React CDN app:

   - Add this CDN script tag after React CDN scripts and before your JS files (for example from [cdnjs](https://cdnjs.com/)): 
    
            <script src="https://cdnjs.cloudflare.com/ajax/libs/react-modal/3.14.3/react-modal.min.js"
            integrity="sha512-MY2jfK3DBnVzdS2V8MXo5lRtr0mNRroUI9hoLVv2/yL3vrJTam3VzASuKQ96fLEpyYIT4a8o7YgtUs5lPjiLVQ=="
            crossorigin="anonymous"
            referrerpolicy="no-referrer"></script>
    
   - Use `<ReactModal>` tag inside your React CDN app.
    

## [General Usage](#usage)

The only required prop for the modal object is `isOpen`, which indicates
whether the modal should be displayed.  The following is an example of using
react-modal specifying all the possible props and options:

```jsx
import ReactModal from 'react-modal';

<ReactModal

  isOpen={
    false
  /* Boolean describing if the modal should be shown or not. */}

  onAfterOpen={
    handleAfterOpenFunc
  /* Function that will be run after the modal has opened. */}

  onAfterClose={
    handleAfterCloseFunc
  /* Function that will be run after the modal has closed. */}

  onRequestClose={
    handleRequestCloseFunc
  /* Function that will be run when the modal is requested
     to be closed (either by clicking on overlay or pressing ESC).
     Note: It is not called if isOpen is changed by other means.
     Receives the triggering event (or null for the
     requestClose() instance method). */}

  beforeRequestClose={
    handleBeforeRequestCloseFunc
  /* Optional asynchronous close confirmation. Receives
     ({ reason, event }) where reason is "escape", "overlay"
     or "programmatic" and event is the original event (null
     for the requestClose() button entry). Return a boolean or
     Promise<boolean>; only the strict value true proceeds to
     onRequestClose. Failed/cancelled rounds can be retried and
     concurrent entries merge into one round. See
     "Asynchronous close confirmation" below. */}

  closeTimeoutMS={
    0
  /* Number indicating the milliseconds to wait before closing
     the modal. */}

  style={
    { overlay: {}, content: {} }
  /* Object indicating styles to be used for the modal.
     It has two keys, `overlay` and `content`.
     See the `Styles` section for more details. */}

  contentLabel={
    "Example Modal"
  /* String indicating how the content container should be announced
     to screenreaders */}

  portalClassName={
    "ReactModalPortal"
  /* String className to be applied to the portal.
     See the `Styles` section for more details. */}

  overlayClassName={
    "ReactModal__Overlay"
  /* String className to be applied to the overlay.
     See the `Styles` section for more details. */}

  id={
    "some-id"
  /* String id to be applied to the content div. */}

  className={
    "ReactModal__Content"
  /* String className to be applied to the modal content.
     See the `Styles` section for more details. */}

  bodyOpenClassName={
    "ReactModal__Body--open"
  /* String className to be applied to the modal ownerDocument.body
     (must be a constant string).
     This attribute when set as `null` doesn't add any class
     to document.body.
     See the `Styles` section for more details. */}

  htmlOpenClassName={
    "ReactModal__Html--open"
  /* String className to be applied to the modal ownerDocument.html
     (must be a constant string).
     This attribute is `null` by default.
     See the `Styles` section for more details. */}

  ariaHideApp={
    true
  /* Boolean indicating if the appElement should be hidden */}

  shouldFocusAfterRender={
    true
  /* Boolean indicating if the modal should be focused after render. */}

  shouldCloseOnOverlayClick={
    true
  /* Boolean indicating if clicking the overlay should close the modal */}

  shouldCloseOnEsc={
    true
  /* Boolean indicating if pressing the esc key should close the modal
     Note: By disabling the esc key from closing the modal
     you may introduce an accessibility issue. */}

  shouldReturnFocusAfterClose={
    true
  /* Boolean indicating if the modal should restore focus to the element
     that had focus prior to its display. */}

  role={
    "dialog"
  /* String indicating the role of the modal, allowing the 'dialog' role
     to be applied if desired.
     This attribute is `dialog` by default. */}

  preventScroll={
    false
  /* Boolean indicating if the modal should use the preventScroll flag when
     restoring focus to the element that had focus prior to its display. */}

  parentSelector={
    () => document.body
  /* Function that will be called to get the parent element
     that the modal will be attached to. */}

  aria={
    {
      labelledby: "heading",
      describedby: "full_description"
    }
  /* Additional aria attributes (optional). */}

  data={
    { background: "green" }
  /* Additional data attributes (optional). */}

  testId={
    ""
  /* String testId that renders a data-testid attribute in the DOM,
    useful for testing. */}

  overlayRef={
    setOverlayRef
  /* Overlay ref callback. */}

  contentRef={
    setContentRef
  /* Content ref callback. */}

  overlayElement={
    (props, contentElement) => <div {...props}>{contentElement}</div>
  /* Custom Overlay element. */}

  contentElement={
    (props, children) => <div {...props}>{children}</div>
  /* Custom Content element. */}
  >
    <p>Modal Content</p>
</ReactModal>
```

## [Using a custom parent node](#custom-parent)

By default, the modal portal will be appended to the document's body.  You can
choose a different parent element by providing a function to the
`parentSelector` prop that returns the element to be used:

```jsx
<Modal
  // ...
  parentSelector={() => document.querySelector('#root')}>
  <p>Modal Content.</p>
</Modal>
```
If you do this, please ensure that your
[app element](accessibility/#app-element) is set correctly.  The app
element should not be a parent of the modal, to prevent modal content from
being hidden to screenreaders while it is open.

## [Refs](#refs)

You can use ref callbacks to get the overlay and content DOM nodes directly:

```jsx
<Modal
  // ...
  overlayRef={node => (this.overlayRef = node)}
  contentRef={node => (this.contentRef = node)}>
  <p>Modal Content.</p>
</Modal>
```

## [Asynchronous close confirmation](#async-close-confirmation)

For editors with unsaved content, pass `beforeRequestClose` to let the modal
coordinate an asynchronous confirmation around every close entry point:

```jsx
<Modal
  isOpen={isOpen}
  onRequestClose={() => setIsOpen(false)}
  beforeRequestClose={({ reason, event }) =>
    new Promise(resolve => {
      // Show your "Discard changes?" dialog; resolve(true) to allow the
      // close, resolve(false) (or reject) to keep the modal open.
      confirmClose(reason, event, resolve);
    })
  }>
  …
</Modal>
```

- `reason` is `"escape"`, `"overlay"` or `"programmatic"`; `event` is the
  triggering DOM event for Escape/overlay and `null` for button entries.
- The return value may be `boolean` or `Promise<boolean>`. Only strict
  `true` notifies `onRequestClose`; `false`, a thrown error or a rejection
  cancels the request without an unhandled rejection and allows a retry.
- While one confirmation round is active, repeated Escape presses, overlay
  clicks and `requestClose()` calls start only one confirmation, keep the
  earliest reason/event and share the same promise. After a successful
  confirmation the lock stays until `isOpen` becomes `false`, so nothing is
  confirmed or notified twice.
- The modal remains controlled: confirmation only calls `onRequestClose`;
  the application updates `isOpen`.
- Without `beforeRequestClose`, Escape and overlay clicks keep the original
  synchronous `onRequestClose(event)` behavior and no locking is added.

### `Modal#requestClose()`

A ref to the `Modal` instance exposes `requestClose()` for custom close
buttons. It runs the same coordinated flow as Escape and overlay clicks with
`{ reason: "programmatic", event: null }` and always returns
`Promise<boolean>`:

```jsx
class Editor extends React.Component {
  modalRef = React.createRef();

  render() {
    return (
      <Modal
        ref={this.modalRef}
        isOpen={this.props.isOpen}
        onRequestClose={this.props.onClose}
        beforeRequestClose={this.props.beforeConfirm}
      >
        <button onClick={() => this.modalRef.current.requestClose()}>
          Save and close
        </button>
      </Modal>
    );
  }
}
```

The promise resolves to `true` when `onRequestClose` was notified and to
`false` when the request was cancelled, when there is no `onRequestClose`,
or when the instance is closing, closed or unmounted. Setting `isOpen` to
`false` externally is a forced close: it invalidates the pending round,
settles waiting `requestClose()` promises with `false` immediately and makes
late confirmation results harmless — including across a close-animation
reopen or an unmount/remount. Background `aria-hidden` state and body classes
for other open modals are never affected by a stale confirmation.

A runnable two-modal example is available under
[`examples/close_request`](https://github.com/reactjs/react-modal/tree/master/examples/close_request)
(`npm start`, then open `/close_request/`), and the browser suite is run with
`npm run test:close-request`. See the
[Async close confirmation guide](examples/close_request.md) for the full
contract.

## [License](#license)

MIT
