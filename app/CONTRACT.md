# Atomic mailbox import

The application currently imports a single message through `ImportOne` and the
real `imapserver.Session.Append`. `ImportBatch` is an already supplied consumer
of `imapserver.SessionMultiAppend`; the interface in
`imapserver/multiappend_contract.go` has no backend implementation in this input.

Use the existing `Options.Caps` to opt in with `imap.CapMultiAppend` (default
absent). Advertise MULTIAPPEND only after authentication, when both that option
and the current session's optional interface are available. Do not extend the
mandatory Session interface. Legacy sessions and the default single-message
path remain usable. There is no requirement to add a typed client command.

The enabled path implements RFC 3502's APPEND message list: each message has its
own optional flags and date followed by its own length-delimited literal;
success ends with one command CRLF and one tagged OK. `APPENDUID` contains the
mailbox UIDVALIDITY and the ordered, compact UID set for all messages. Preserve
8-bit bytes and the existing literal/literal8/UTF8 forms, per-message APPENDLIMIT
and LITERAL+/LITERAL- admission rules. The independent fixtures use ordinary
literals only; new tests must also cover metadata and the prior forms.

Call BeginAppend before accepting the first payload. Append consumes and owns
each complete message and its metadata. No staged message, UIDNEXT increment or
EXISTS event is visible to other sessions. After the full command syntax and
all payloads succeed, Commit publishes the whole batch, assigns increasing UIDs
in input order, and queues only the final mailbox message count once. The memory
backend must not hold its mailbox lock while waiting for input or writing to a
connection. Concurrent ordinary imports may complete during staging; their UIDs
are independent of the subsequently committed batch. Do not undo published
single-message Append calls to simulate atomicity.

A zero-length literal cancels the whole enabled batch with tagged NO, including
when it occurs after valid messages. Begin, Append or Commit errors abort the
uncommitted transaction exactly once in the server; Abort itself is idempotent.
Commit errors guarantee no publication. A disconnected or truncated literal
aborts and cannot commit. Preserve the first backend/protocol failure rather
than turning it into a later parse error. No uid or tracker updates are consumed
by a failed transaction in the memory backend. This stronger UIDNEXT guarantee
is an application requirement, in addition to RFC 3502 atomic message visibility.

If a synchronizing literal is rejected before continuation, return the failure
without waiting for its unsent payload; the next command can follow that
literal header. If an admitted literal fails partway, consume its remaining
declared bytes. After a batch failure, consume any subsequent non-synchronizing
message literals and metadata to the batch's actual command end, returning only
one tagged failure. Do not send new continuations after failure: a subsequent
synchronizing header is a rejection boundary. For legal bounded input, a NOOP
after that boundary must still complete. Message CRLF, braces, tags and command
words are payload, not command boundaries. Malformed syntax with an unknowable
frame length may close the connection after a protocol error; it must abort.

Use standard Go tests in `imapserver/imapmemserver/multiappend_test.go`, named
TestMultiAppendWire, TestMultiAppendAtomic, TestMultiAppendRecovery. Wrap each
with `taskcheck.Run` and use `c.Check` for actual message/response/state assertions.
Tests should use real local connections and channel-controlled interleavings,
not sleeps; timeouts may fail a hung test. Cover sync/non-sync mixing, partial
body invisibility, independent imports during staging, complete batch visibility,
staging and commit errors, truncation, cancellation, failure recovery and legacy
sessions. Retain the upstream tests and add a README example.

Create `examples/import_batch/main.go`. From the source root, the command
`go run ./examples/import_batch out/demo.json` must start a local service, consume
all three `fixtures/*.eml` using the real ImportBatch and new backend, read the
committed messages back, and write fresh JSON with `uids`, `uid_next`, `bodies`.
The first two fixtures use Seen and Flagged respectively, the third no flags;
their dates are 2024-02-03/04/05 09:00:00 UTC. The expected UID array is [1,2,3],
UIDNEXT is 4, and bodies are the complete fixture strings in order. Create the
output parent directory when needed; errors must produce a nonzero exit.

`bash task_support/run.sh baseline` runs existing production behavior only.
`bash task_support/run.sh target` additionally requires nonempty named tests,
normal test completion with assertions, the independent wire/backend consumer,
and the newly generated example output. Go dependencies and licenses are in
vendor. Go, Bash and Node are the only runtimes; no external IMAP service is used.
