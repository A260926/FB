Use Node.js 18 or newer. All production files under lib/ and the package entry
points are unchanged upstream files. Optional native accelerators are unnecessary;
the supplied author baseline disables them. There is no npm installation step.

Current author evidence:

    node task_support/install.cjs
    node task_support/baseline.cjs

This exercises the existing HTTP/1.1 production client and server in separate
processes, checks native HTTP/2 support, and records the missing H2 integration.
It does not test or implement the requested feature.

Add test/http2-contracts.mjs with a default-exported array containing exactly
three cases named handshake, isolation, and closing. Each case has the shape
{ name: 'handshake', async run(assert) { ... } }. Use the supplied assert argument
for observable checks. Each group must run at least one assertion and must not
set skip or todo. Use Node's http2 module and a child-process server, requiring
the production package for both WebSocket endpoints. Document the new API and
include a JavaScript usage example.

    node task_support/run-target.mjs

The runner rejects a missing file, empty export, missing/duplicate group, skipped
group, group without assertions, premature process exit, timeout, and thrown
error. The target file is intentionally absent in the initial tree.
