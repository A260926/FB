#!/bin/sh
set -eu
test -f src/tests/functional/form_error_frame_tests.js
exec sh task-support/node22.sh sh -ec 'node_modules/.bin/rollup -c && node_modules/.bin/playwright test --config task-support/playwright.config.mjs src/tests/functional/form_error_frame_tests.js'
