Source: https://github.com/text-mask/text-mask
Commit: 120393e0de2c4c7742fb600ff8c5a72ddf3e58cf
License: Unlicense (LICENSE, copied from core/LICENSE).

core/src and vanilla/src are unchanged upstream production files. core/test keeps original context-only Babel/Mocha tests; the executable core baseline runs unchanged conformation/caret modules. A separate browser runner uses a real Chrome HTMLInputElement. support/browser-baseline.mjs serves extensionless source imports without transforming files. It requires local Node >=22.15 and an installed Chrome/Chromium (CHROME_BIN override). No npm packages or network downloads.

Run core baseline: node --import ./support/register.mjs --test support/core-baseline.test.mjs
Run real browser baseline (requires working local Chrome): node --test support/browser.test.mjs
The source-only register hook resolves upstream extensionless imports. It does not modify or transpile any production file.
The original core/test files are context only; their historical Babel/Mocha dependencies are not part of the executable Node baseline.
