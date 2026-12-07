# Nested menu workbench

This is a reduced source distribution of Accessible Menu. The ISC license is in LICENSE. The production Menubar and its import closure are unchanged. No package installation is needed.

Use Node.js 22 or newer and an installed Chrome/Chromium. Set CHROME_BIN to its executable, or put chromium on PATH. Run `node task_support/browser.mjs --baseline` for ordinary menu behavior. Run `node task_support/browser.mjs --serve` and open the printed URL for the two nested menus. The pages import src directly; no generated bundle or network dependency is used.

The default command `node task_support/browser.mjs` also requires tests/menu-intent.test.js. Export async run(check) from that file and use check(condition, message). Missing files, exceptions, or zero assertions fail the command. The runner uses a temporary browser profile and a loopback HTTP server, then removes the profile.
