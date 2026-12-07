# Author seed support
This support contains no grid stepping implementation and no grid target tests.
Node 26 was used. Install with `npm ci --prefix .support-tools --cache .support-tools/.npm-cache --ignore-scripts --no-audit --no-fund` and run `node --import ./.support-tools/register.mjs .support-tools/smoke.mjs`.
The public npm registry is needed on a fresh machine. The support lockfile pins Happy DOM and all transitive dependencies. Neither node_modules nor a local cache is a delivered offline dependency.
register.mjs only loads unchanged upstream ES module files and resolves their extensionless relative imports. smoke.mjs exercises the existing initialization, update, static formatting and fixed wheel offset; assertions mirror currently supported behavior and do not test the proposed grid feature. Future tests can import `Window` from `../.support-tools/dom.mjs`, initialize DOM globals and dynamically import `../src/main.js`.
Upstream: https://github.com/autoNumeric/autoNumeric, commit 526285becf7a4a358382cfc16a196de984369916, MIT, LICENSE.
Happy DOM 20.8.4 is MIT licensed; dependency versions, sources, integrity and license metadata are recorded in package-lock.json. Original upstream source and licensing are preserved. Happy DOM does not cover real browser layout or native wheel behavior. The full upstream Karma/WebDriver toolchain was not installed or run.
