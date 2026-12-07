These launchers use Node.js built-ins. Upstream code remains under its MIT license.

`node support_files/upstream-smoke.cjs` executes the original content-script
send/receive methods with small UI and options boundary stubs. It checks only the
existing one-field text/selection protocol and synthetic input echo suppression.
It does not exercise a real browser or implement page-wide connection handling.

`node support_files/run-target.cjs` requires the future regression file and
executes it through Node's test runner. Missing files, empty runs and failed tests
fail. No target implementation or regression cases are supplied here.
