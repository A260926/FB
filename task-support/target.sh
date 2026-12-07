#!/bin/sh
set -eu
test -f test/browser/hash_history_tests.js
exec node_modules/.bin/playwright test --config task-support/playwright.config.mjs test/browser/hash_history_tests.js
