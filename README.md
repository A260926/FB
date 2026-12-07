Requires Node.js 26+ and Chrome/Chromium. No npm install.

CHROME_BIN=/path/to/chrome node tools/check.mjs baseline
node tools/serve.mjs
node tools/check.mjs target

The page is http://127.0.0.1:8080/src/ and input is fixtures/overlapping.svg. The target command requires the new browser test and example. Production editor and checked-in browser libraries are unchanged from Method Draw; embedded notices and LICENSE are retained. The browser executable is an environment prerequisite.
