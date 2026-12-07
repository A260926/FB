Run `deno run -A support_files/run-target.js` from the source root after adding
the requested regression file. This launcher runs that file through the existing
shoulda framework in its own process, rejects missing/empty/failed tests, then
runs the existing vomnibar page and UIComponent tests in another process.

It provides no input buffering, selection editing, focus handshake, cancellation
logic, or target regression cases. Production code and existing tests stay at the
pinned upstream commit, under MIT-LICENSE.txt.

Deno resolves external dependencies from deno.json and deno.lock, including jsdom.
An empty dependency cache requires downloads. This is not an offline package;
these unit tests use jsdom and Chrome API stubs rather than a real browser.
