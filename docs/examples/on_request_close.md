# onRequestClose Callback

This example shows how you can use the `onRequestClose` prop with a function to perform actions when closing.

This is especially important for handling closing the modal via the escape key.

Also more important if `shouldCloseOnOverlayClick` is set to `true`, when clicked on overlay it calls `onRequestClose`.

`onRequestClose` is always controlled: react-modal only asks your app to close; you update `isOpen` yourself.

## Asynchronous confirmation

If closing requires an asynchronous confirmation (for example an unsaved-changes dialog), use the optional
[`beforeRequestClose`](close_request.md) prop together with the `requestClose()` instance method. It coordinates
Escape, overlay clicks and custom buttons into a single coalesced `Promise<boolean>` round and handles rejection,
retry, external `isOpen={false}` overrides and unmount cleanup.

[onRequestClose example](https://codepen.io/claydiffrient/pen/KNjVBx)
