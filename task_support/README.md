# Local source runner

Use Node.js 22.6 or newer (`node:stream.duplexPair` is used by the baseline). No install step is needed. `run.cjs` loads the current `index.js` and production `lib` files directly in a fresh Node process. Optional native accelerators are disabled by `WS_NO_BUFFER_UTIL=1` and `WS_NO_UTF_8_VALIDATE=1`; Node's built-in Buffer, streams and zlib are used. Relevant upstream Mocha tests are retained for reference; running them requires their separate development tooling.

Run the existing behavior checks with `node task_support/run.cjs baseline`. They exercise masked fragmented messages with an interleaved ping, current whole-frame buffering, permessage-deflate and a pair of real WebSocket objects over Node's in-memory duplex transport.

Add `test/message-stream.cjs`, exporting an async function receiving `{ WebSocket, Receiver, Sender, PerMessageDeflate, run }`. Await `run(name, async assert => { ... })` once for each group: `incremental`, `backpressure`, `compression`, `lifecycle`, and `compatibility`. The argument is Node's strict assert API. Use concrete content/state assertions in every group. The API objects come from the current production files. Run `node task_support/run.cjs target`.

Keep new regression and example files tracked by Git. The supplied `.gitignore` only excludes upstream cache/editor directories and does not exclude `task_support`, `test/message-stream.cjs`, or `examples`.
