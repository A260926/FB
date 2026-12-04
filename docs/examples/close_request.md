# Asynchronous close confirmation

`onRequestClose` is the controlled callback react-modal invokes when a close
is requested (Escape, overlay click or a programmatic call). By default it
is synchronous: your app sets `isOpen={false}` and the modal closes.

When closing needs an asynchronous decision — for example an "unsaved
changes" dialog that asks the user to discard, save or cancel — pass the
optional `beforeRequestClose` prop. React-modal coordinates the whole
confirmation round itself, so Escape, overlay clicks and custom buttons all
share the same flow and the same locking rules.

## The `beforeRequestClose` prop

```jsx
<Modal
  isOpen={isOpen}
  onRequestClose={handleRequestClose}
  beforeRequestClose={({ reason, event }) => confirmClose(reason, event)}
>
  …
</Modal>
```

It receives a single object:

- `reason` — where the request came from:
  - `"escape"` — the `Escape` key (only when `shouldCloseOnEsc` is true),
  - `"overlay"` — an overlay click that passed the existing
    `shouldCloseOnOverlayClick` and content/overlay drag rules,
  - `"programmatic"` — a call to the modal instance's `requestClose()`
    method (a custom close button).
- `event` — the original DOM event for `"escape"` and `"overlay"` entries
  (the React synthetic event passed to the handler), or `null` for
  `"programmatic"` button entries.

The function may return:

- a synchronous boolean, or
- a `Promise<boolean>`.

Only the strict value `true` allows the close: react-modal then calls
`onRequestClose` exactly once with the retained event. Every other result
(`false`, `undefined`, …), a synchronous throw or a rejected promise cancels
the request. The rejection is handled internally, so no unhandled rejection
is produced, and the next close gesture starts a fresh confirmation — you
can retry.

React-modal never closes the controlled modal itself. After a successful
confirmation it only notifies `onRequestClose`; your handler is still
responsible for setting `isOpen` to `false` (and for any close timeout
animation via `closeTimeoutMS`).

## The `requestClose()` instance method

Attach a ref to `<Modal>` and call `requestClose()` from your own close
button so it goes through the identical coordinated flow instead of calling
`onRequestClose` directly:

```jsx
class EditorModal extends React.Component {
  modalRef = React.createRef();

  handleCloseButton = () => {
    this.modalRef.current.requestClose().then(allowed => {
      // `allowed` is true when onRequestClose was notified,
      // false when the request was cancelled or could not run.
    });
  };

  render() {
    return (
      <Modal
        ref={this.modalRef}
        isOpen={this.props.isOpen}
        onRequestClose={this.props.onClose}
        beforeRequestClose={this.beforeRequestClose}
      >
        <button onClick={this.handleCloseButton}>Close</button>
      </Modal>
    );
  }
}
```

`requestClose()` always returns a `Promise<boolean>`:

- resolves to `true` when the confirmation passed and `onRequestClose` was
  notified;
- resolves to `false` when the confirmation returned a non-`true` value,
  threw or rejected, when the round was interrupted, or when the modal is
  closing, closed or unmounted;
- resolves to `false` when no `onRequestClose` prop is configured.

The programmatic entry always reports `{ reason: "programmatic", event: null }`.

## Coalescing concurrent entries

While one confirmation round is running — the `beforeRequestClose` call has
not settled yet, or it settled with `true` and the owner has not yet flipped
`isOpen` to `false` — additional Escape presses, overlay clicks and
`requestClose()` calls do **not** start another confirmation and do **not**
notify `onRequestClose` again. They join the active round:

- the earliest `reason` and `event` are preserved and passed to
  `beforeRequestClose` and later to `onRequestClose`;
- every `requestClose()` caller receives the exact same promise.

While the confirmation is pending the modal stays fully interactive: focus
trapping, the background `aria-hidden` bookkeeping and the
`ReactModal__Body--open` / `htmlOpenClassName` classes keep working.

When `beforeRequestClose` is not provided, Escape and overlay clicks keep
the original synchronous behavior — `onRequestClose(event)` is called
directly and no extra locking is applied. The
`shouldCloseOnEsc`, `shouldCloseOnOverlayClick`, plain-content-click and
content-to-overlay drag rules are unchanged.

## External close, reopen and unmount

Setting `isOpen={false}` directly is a forced close that bypasses
confirmation and immediately invalidates the active round:

- waiting `requestClose()` promises settle with `false` right away; they do
  not wait for the confirmation promise;
- a late `true` (or rejection) from the old confirmation is ignored and can
  never call `onRequestClose`, refocus the old modal or remove background
  state still owned by another open modal;
- reopening (including during a `closeTimeoutMS` animation) starts a new
  round with fresh state;
- unmounting the modal while a confirmation is pending settles its
  `requestClose()` callers with `false` and runs the normal cleanup
  (classes, `aria-hidden` counters, focus return). Remounting creates a new
  instance; stale confirmation results cannot reach it.

This makes the feature safe with multiple simultaneously open modals, where
the module-level body class and `aria-hidden` counters are shared.

## Runnable example

A self-contained, operable example with two simultaneously open editor
modals, controllable confirmation promises, a `closeTimeoutMS` animation and
external force-close buttons lives in
[`examples/close_request`](https://github.com/reactjs/react-modal/tree/master/examples/close_request).

Run the local development server and open `/close_request/`:

```sh
npm start
# then visit http://127.0.0.1:8080/close_request/
```

The browser test suite for this flow (two modals, controllable deferred
confirmations and close timers, rejection retry, cross-entry merging,
external-close-then-reopen and unmount cleanup) runs with:

```sh
npm run test:close-request
```
