# Testing

When using React Test Utils with this library, here are some things to keep in mind:

- You need to set `isOpen={true}` on the modal component for it to render its children.
- You need to use the `.portal` property, as in `ReactDOM.findDOMNode(renderedModal.portal)` or `TestUtils.scryRenderedDOMComponentsWithClass(Modal.portal, 'my-modal-class')` to acquire a handle to the inner contents of your modal.

## Running the browser suites

- `npm test` runs the upstream Karma + ChromeHeadless suite (`specs/index.js`).
- `npm run test:close-request` runs the dedicated browser suite for the
  asynchronous close-confirmation feature (`specs/Modal.closeRequest.spec.js`
  via `karma.close-request.conf.js`). It drives two simultaneously open modals
  with controllable `beforeRequestClose` promises and `closeTimeoutMS` timers,
  covering rejection retry, cross-entry coalescing, external-close-then-reopen
  and unmount cleanup.

Both commands use webpack 4; on Node 17+ they set
`NODE_OPTIONS=--openssl-legacy-provider` for the legacy md4 hashing. A browser
that can launch (Chrome/Chromium) and permission to bind the local Karma port
are required.
