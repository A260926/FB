Use Node.js 22+ and Chrome/Chromium; CHROME_BIN may point to the browser executable, otherwise chromium is used. No npm install or build is needed. All production modules under src/trix are upstream source. DOMPurify 3.4.13 is fixed under vendor/dompurify with license and source commit. The HTTP transport resolves source aliases and JSON version imports in memory, without changing implementation files or providing stubs.

node task_support/browser.mjs --baseline runs the actual trix-editor custom element, ClipboardEvent/beforeinput import, parser, document, view, hidden input serialization, undo/redo and JSON load in native Chromium.

node task_support/browser.mjs runs that baseline and requires tests/list-numbering.test.js. Export async function run(check) and call check(boolean, message) for each observable assertion. An absent module, empty run, thrown error or failed assertion fails the process. Helpers createEditor, pasteHTML and tick in task_support/editor.js use native DOM and production Trix. pasteHTML sends paste then beforeinput when the paste was not handled, following the level-2 browser input route.

node task_support/browser.mjs --serve serves the interactive demo on the printed loopback URL. Source changes are read directly; tests and the runner must not carry a second list implementation.
