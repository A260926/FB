# Quill

This is the main package of Quill.

## Optional module: `reviewFollow`

`reviewFollow` adds locally-fed collaborator selection decorations (name labels,
collapsed carets, per-line cross-line rectangles) and viewport-only following of
a selected peer. It never moves the local selection, steals focus, or touches
`getContents` / clipboard / history.

Message interface (supplied by the host; no network transport):

```ts
interface ReviewSelectionMessage {
  peerId: string;          // registered collaborator id
  sessionId: string;       // peer must explicitly open a session first
  seq: number;             // strictly increasing within one session; restarts per session
  range: { index: number; length: number }; // Quill coordinates at send time
}
```

Register names/colors with `registerPeer(peerId, { name, color })`, open a
session with `openSession(peerId, sessionId)`, feed messages with
`receiveMessage(message)`, and follow with `follow(peerId)` / `resume()` /
`pause()` / `removePeer(peerId)` / `destroy()`. Subsequent Deltas map the
ranges (start right-biased, end left-biased, collapsed caret right-biased,
embeds count as one unit; fully deleted ranges collapse to the deletion
point).

See [`demo/review-follow/README.md`](./demo/review-follow/README.md) for the
full API, semantics and demo startup (`npm run demo:review-follow -w quill`,
then open http://localhost:9082). The real-browser spec is
[`test/unit/modules/review-follow.spec.ts`](./test/unit/modules/review-follow.spec.ts).
