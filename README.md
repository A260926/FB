Elix production-source subset, MIT; original modules are unmodified. Node.js 22+ and a local Chrome/Chromium are required. Set CHROME_BIN if Chrome is not in a standard location. No npm dependencies or network installation are used.

From this directory, run `node support/run.mjs baseline`. The browser loads native modules and real DOM fixtures. For the new behavior, add test/theme-background.mjs exporting cases.composition, topology, lifecycle, isolation, each accepting check(condition, label), then run `node support/run.mjs target`. Missing files, missing groups and fewer than two assertions per group fail. These are browser tests, not a simulated CSS engine.

Open examples with a browser allowing local module loading. The CLI runner uses --allow-file-access-from-files. The local browser executable is a platform prerequisite and is not bundled.
