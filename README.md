Requires Node.js 26+. No npm install, compiler package or remote service.

node tools/check.mjs baseline
node app/server.mjs
node tools/check.mjs target

The app listens on http://127.0.0.1:8080. Its cases come from fixtures/responses.json. Source is the real Hono Node Server adapter at 3c196345fe048ee219a4ff05ea616488858fbdfb, MIT. Only the listener dependency closure is included. Local TS imports were given explicit .ts suffixes to support Node's built-in type stripping; algorithms are unchanged. Node's HTTP server, streams, browser fetch and the actual getRequestListener are used. The enforcement option is the requested future work; current baseline exercises existing valid responses and actual writable backpressure. The target command rejects missing new regression and replay files.
