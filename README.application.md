# Mail import component

This input retains go-imap's production client, protocol, server, memory backend
and its server/internal tests. The local `app` adapter and synthetic messages
exercise the real single-message import chain. `ImportBatch` consumes the new
optional public contract, whose implementation is intentionally not present.
See `app/CONTRACT.md` for the requested behavior and example output.

Requirements: Go 1.19 or later with a local toolchain, Bash, Node.js. No services,
TLS keys, shell mail clients or network package downloads are needed at runtime.
The listener binds only to 127.0.0.1 and uses explicit synthetic test credentials.

Run `bash task_support/run.sh baseline` for the existing functionality. After
implementing the extension run `bash task_support/run.sh target`. Offline Go
settings and `-mod=vendor` are set by that entry point. Tests use their usual
Go 45-second timeout; this runtime limit is not a performance contract.
