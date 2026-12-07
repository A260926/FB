# Order receipt outbox

This Go service receives immutable order receipts over HTTP, stores one JSON
snapshot per job and submits them to a trusted local SMTP relay. This initial
version records only a whole-message queued/sent/failed result. It does not
implement recipient recovery or automatic retries. Run the normal fixture with:

```sh
bash task_support/run.sh baseline
GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off go run ./cmd/maild -data var/outbox -relay 127.0.0.1:2525
```

`POST /jobs` accepts `{ "id": "order41", "from": "orders@example.test", "to":
["alice@example.test"], "message": "...RFC822 with CRLF..." }`, returns 201 and
freezes those values. IDs are ASCII letters, digits, `_` or `-`, 1–64 bytes;
recipient addresses are unique and cannot contain CR/LF or angle brackets.
`GET /jobs/order41` returns the snapshot; `POST /jobs/order41/attempt` makes one
submission. Only one process may own a spool directory. A trusted local relay
is assumed; authentication, TLS setup, MIME construction and scheduling are
outside this component. Public service entry points are `New`, `Create`, `Get`,
`Attempt` and `ServeHTTP`. `Store` is the persistence seam for deterministic
failure/restart tests. `FileStore.Save` uses temp-file, sync, rename, directory
sync; after an error callers must treat the disk outcome conservatively.

## Recipient workflow to add

Keep the envelope order in `recipients: [{"address":"...","state":"..."}]` in
all successful job responses. New recipients start `pending`. Attempts select
only `pending`/`retryable`; a no-op returns 200 and does not dial. A full SMTP
response in the 4xx class is retryable and 5xx is rejected; a 250 after DATA is
server acceptance, not proof that a mailbox has received it. Preserve whole-job
`state: "sent"` when every recipient is delivered. The other aggregate labels
may summarize the recipient states. Keep revision increasing for completed
attempts and resolutions which change a snapshot; intermediate checkpoint
writes may share that operation's revision. A no-op or rejected API call must
not increase it. Final reads after restart must preserve committed changes.

After RCPT, checkpoint the successful set as `in_flight` before sending DATA.
A failed checkpoint forbids DATA. Once 354 permits content, lost connection or
missing/malformed final reply makes that set `unknown`; do not infer delivery
from a Message-ID. An explicit DATA-command or final DATA rejection uses its
4xx/5xx result. Before 354, network failure leaves unresolved eligible addresses
retryable; already recorded permanent RCPT refusals remain rejected. Recover
any durable `in_flight` conservatively to `unknown` before accepting HTTP work,
including crashes which occurred between the checkpoint and sending DATA.
If persisting the final 250 fails, return 500 and do not automatically resend.
On restart an old in_flight checkpoint becomes unknown; if the complete final
delivered snapshot reached disk before the failure, preserve delivered.
`Store.Save` failure can have committed the candidate or retained the old
snapshot; the service must not replace a potentially durable unknown with a
fresh pending state. Failures before the checkpoint must not claim delivery.
Each attempt dials a fresh client and closes it on completion or failure.

`POST /jobs/{id}/resolve` accepts this JSON and returns the persisted snapshot:

```json
{"revision":7,"decisions":[{"address":"alice@example.test","action":"retry"}]}
```

The decisions list must be nonempty and contain each selected address at most
once. `accept`, `retry`, `abandon` map unknown to delivered, retryable, rejected.
Unknown addresses, actions, duplicate decisions or non-unknown recipients give
400; stale revision gives 409. Validate the whole list before saving anything;
a persistence error gives 500 and no partial decision set may be applied.
A missing job gives 404. Concurrent attempt/resolve on the same job gives 409
rather than overwriting a result; independent jobs and GET remain responsive
while SMTP is blocked. Successfully persisted SMTP rejections or connection
uncertainty are 200 job results. Infrastructure/persistence failures are 500.
This workflow intentionally cannot promise exactly-once network delivery.

## Development checks

The seed includes an unmodified pinned `go-smtp` client and its small SASL
dependency under vendor; no fetch is needed. `internal/smtptest` is a scripted
loopback peer, not a replacement transport implementation. It records actual
SMTP envelopes and dot-decoded bodies, supports RCPT/final status, reply gates
and lost final acknowledgements.

Add `internal/outbox/delivery_test.go`, with the three top-level tests named in
the task, using `task_support/taskcheck.Run` and `Check`. Check real behavior;
missing/empty tests, zero assertions, skips, failures and early os.Exit do not
satisfy the runner. Include a deterministic final-save failure through a Store
wrapper and process termination around DATA, rather than relying on sleeps.
Add `examples/recovery/main.go`, a runnable example using the actual HTTP
handler and loopback peer, that creates partial delivery, lost confirmation,
then explicit operator resolution. It writes `reports/recovery.json` from the
responses with this shape:

```json
{"stages":[{"name":"partial","states":["delivered","retryable","rejected"]},{"name":"unknown","states":["unknown"]},{"name":"resolved","states":["delivered"]}]}
```

Run `bash task_support/run.sh target`. The runner removes old reports, requires
and executes the new tests/example, runs the race detector, builds the real
HTTP server and runs the fixed `task_support/probe` consumer. That consumer
independently checks partial retry envelopes and exact body bytes, kills the
server only after the relay reads DATA, checks the pre-existing disk checkpoint,
restarts the server and exercises unknown resolution through HTTP. Reports
are generated outputs and are not initial fixtures. No SMTP extension work or
new external dependencies are needed.

## Source provenance

Application, fixtures, local relay and support files are synthetic author work.
`vendor/github.com/emersion/go-smtp` is unchanged upstream v0.26.0,
commit eb903bcc09670a2b04a7b5f210c29c465289df1a, MIT.
`vendor/github.com/emersion/go-sasl` is unchanged upstream
b788ff22d5a6b3970cde181998f52658a475bffc, MIT. Each package retains its LICENSE. No credentials or
external service accounts are supplied.
