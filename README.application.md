# Mail import component

This input retains go-imap's production client, protocol, server, memory backend
and its server/internal tests. The local `app` adapter and synthetic messages
exercise both the single-message import chain (`ImportOne`) and the atomic
multi-message path (`ImportBatch`). The optional `SessionMultiAppend` contract
declared in `imapserver/multiappend_contract.go` is implemented by the wire
handler in `imapserver/multiappend.go` and the in-memory backend in
`imapserver/imapmemserver/multiappend.go`; see `app/CONTRACT.md` for the full
behavior, recovery rules and example output.

Requirements: Go 1.19 or later with a local toolchain, Bash, Node.js. No services,
TLS keys, shell mail clients or network package downloads are needed at runtime.
The listener binds only to 127.0.0.1 and uses explicit synthetic test credentials.

Run `bash task_support/run.sh baseline` for the existing functionality, or
`bash task_support/run.sh target` for the additional MULTIAPPEND tests, the
independent wire/backend consumer and the regenerated example output. The
example program can also be run directly from the repository root:

    go run ./examples/import_batch out/demo.json

Offline Go settings and `-mod=vendor` are set by that entry point. Tests use
their usual Go 45-second timeout; this runtime limit is not a performance
contract.
