# Async close confirmation

Some modals hold unsaved content. Instead of closing immediately when the user
presses Escape, clicks the overlay or presses a custom close button, you can
gate the close request behind `beforeRequestClose`.

```jsx
function App() {
  const [isOpen, setIsOpen] = React.useState(true);
  const [dirty, setDirty] = React.useState(false);
  const modalRef = React.useRef(null);

  // Resolve `true` to allow the request; `false` (or a rejection) cancels it.
  function beforeRequestClose({ reason, event }) {
    if (!dirty) return true;
    return someAsyncConfirm(reason, event);
  }

  return (
    <Modal
      ref={modalRef}
      isOpen={isOpen}
      onRequestClose={() => setIsOpen(false)}
      beforeRequestClose={beforeRequestClose}
    >
      <button onClick={() => modalRef.current.requestClose()}>Close</button>
    </Modal>
  );
}
```

The callback receives one argument, `{reason, event}`:

| `reason`       | Trigger                                          | `event` |
| -------------- | ------------------------------------------------ | ------- |
| `"escape"`     | Escape key, subject to `shouldCloseOnEsc`        | keydown |
| `"overlay"`    | Overlay click, subject to `shouldCloseOnOverlayClick` | click |
| `"programmatic"` | `modalRef.current.requestClose()` (custom button) | `null` |

Only a strict `true` (or a promise fulfilled with a strict `true`) allows the
request to call `onRequestClose`. `false`, a thrown error and a rejected
promise all cancel the request; no unhandled rejection is produced and a later
action can retry.

While a confirmation is pending, `react-modal` keeps the modal open and
interactive — focus trapping, the background `aria-hidden` and the open body
class all remain in effect. Every entry point (Escape, overlay click and
`requestClose()`) merges into that single confirmation, keeping the earliest
`reason`/`event`, and all button entries return the same
`Promise<boolean>`.

`react-modal` never sets `isOpen` itself. An approved request only calls
`onRequestClose`, and the caller updates `isOpen`. Setting `isOpen` to `false`
directly is a forced close: it bypasses confirmation and cancels a pending
request. Unmounting or force-closing also settles a pending request to `false`
immediately, without waiting for the confirmation promise, and any late result
is ignored (it never notifies a reopened modal or touches the background state
of another open modal).

When `beforeRequestClose` is not provided, Escape and overlay clicks keep the
original synchronous `onRequestClose` behavior.

A runnable two-modal demo lives in `examples/basic/close_request/`.
