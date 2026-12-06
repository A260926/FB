# onRequestClose Callback

This example shows how you can use the `onRequestClose` prop with a function to perform actions when closing.

This is especially important for handling closing the modal via the escape key.

Also more important if `shouldCloseOnOverlayClick` is set to `true`, when clicked on overlay it calls `onRequestClose`.

[onRequestClose example](https://codepen.io/claydiffrient/pen/KNjVBx)

## Async close confirmation

If closing should wait for an asynchronous check (for example, asking the user
to save unsaved edits), add `beforeRequestClose`. It receives
`{reason, event}` — where `reason` is `"escape"`, `"overlay"` or
`"programmatic"` — and returns a boolean or a `Promise<boolean>`. Only a
strict `true` lets `onRequestClose` run; `react-modal` never changes `isOpen`
itself.

```jsx
function EditorModal() {
  const [isOpen, setIsOpen] = React.useState(true);
  const modalRef = React.useRef(null);

  function confirmClose() {
    // Resolve with `true` to allow the close request, or `false` to keep it.
    return window.confirm("Discard unsaved changes?");
  }

  return (
    <Modal
      ref={modalRef}
      isOpen={isOpen}
      onRequestClose={() => setIsOpen(false)}
      beforeRequestClose={confirmClose}
    >
      <button onClick={() => modalRef.current.requestClose()}>Close</button>
    </Modal>
  );
}
```

Escape, overlay clicks and `modalRef.current.requestClose()` share one
confirmation while it is pending. The method always returns a
`Promise<boolean>` (`true` when `onRequestClose` was notified, `false` when the
request was cancelled or cannot be made).

See the repository's `examples/basic/close_request/index.js` for a runnable
two-modal demo.
