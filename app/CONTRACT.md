# Stored session key rotation

The existing `NewDemo(nil)` application calls SCS LoadAndSave for login, profile,
visit and logout, with the real memstore. The default GobCodec and its public
Codec interface stay compatible. No token or cookie encryption feature is being
requested. Implement the following optional codec in the root scs package:

```
func NewRotatingCodec(primary string, keys map[string][]byte, allowLegacy bool) (*RotatingCodec, error)
func (c *RotatingCodec) ReplaceKeys(primary string, keys map[string][]byte) error
func (c *RotatingCodec) Encode(time.Time, map[string]interface{}) ([]byte, error)
func (c *RotatingCodec) Decode([]byte) (time.Time, map[string]interface{}, error)
func (c *RotatingCodec) DecodeForMigration([]byte) (time.Time, map[string]interface{}, []byte, error)
```

Every key is exactly 32 bytes, IDs match `[A-Za-z0-9_-]{1,32}`; the primary must
exist. Invalid construction/replacement returns error; a failed replacement leaves
the preceding snapshot intact. Deep-copy keys and publish an immutable full snapshot.
Each operation selects one snapshot. Use crypto/aes, cipher.NewGCM and crypto/rand:
`SCSENC1\x00` (8 literal bytes), one-byte key-ID length, key ID, 12-byte nonce, then
GCM ciphertext including its authentication tag. Plaintext is exactly GobCodec.Encode
of the original deadline and values. GCM associated data is the entire prefix through
key ID, excluding nonce. Never reuse a nonce intentionally. No compression is used.

Decode accepts only keys in its snapshot. A missing key, invalid envelope, truncated
nonce/ciphertext or failed authentication returns error without a migration candidate.
With allowLegacy=true only non-envelope input may be tried as GobCodec; an input starting
with the exact 8-byte magic must not fall back to gob on any error. With allowLegacy=false
all non-envelope input fails. No silent fresh session on a codec error. Tests should
create an independent old-key envelope using the standard library rather than trusting
only encode-then-decode against the same implementation.

DecodeForMigration returns a replacement byte slice only for accepted plaintext or a
non-primary key. Decode and replacement encoding must share the same snapshot; candidate
uses that snapshot's primary and the original deadline/values. Already-primary records
return a nil candidate. Deadline and store expiry are different: neither may move merely
because storage encryption changed. Retiring a key makes records still under it unreadable;
a record already migrated remains readable. Normal Decode discards the candidate.

Load detects this optional method; keep per-request original bytes and candidate, with
copies where necessary. A loaded expired absolute deadline is not migrated. For a plain
read (no IdleTimeout renewal), attempt migration in the same pre-response path used by
LoadAndSave's Write/WriteHeader/empty response. Do not set status Modified just to migrate.
After a successful direct Load, `SessionManager.Migrate(ctx) error` provides the same
operation for manual API users; repeated calls on one loaded request are harmless. It
must not call Store.Commit or Set-Cookie. Modified/Committed/Destroyed state means the
normal application operation wins: drop its pending migration, with no extra store write.
IdleTimeout remains a normal modification, encoding via the current primary.

Optional store capability (do not add required methods to Store):
```
CompareAndSwap(token string, before, after []byte) (bool, error)
CompareAndSwapCtx(context.Context, string, []byte, []byte) (bool, error)
```
Prefer the context method when available, pass the original request context and use the
same token mapping as doStoreFind, including HashTokenInStore. No capability: skip the
migration without error. CAS must atomically replace only an existing nonexpired byte-
identical record and retain its exact stored expiration. Implement it in memstore; take
ownership of replacement bytes so subsequent caller mutation cannot mutate the record.
CAS false is a normal lost race: discard pending candidate and leave response/session
values alone. An actual storage error propagates through Migrate / existing ErrorFunc,
before successful business headers/body. Do not retry an old candidate against newer
bytes. After a failed storage operation a later explicit Migrate may retry against the
same original bytes. This is storage-maintenance protection; ordinary business Commit's
existing last-writer behavior is unchanged. Do not implement general session transactions.

Add rotation_test.go, with task_support/taskcheck.Run and c.Check in the three named
groups. Include old-key/plaintext/primary reads, invalid snapshots and corrupted envelopes,
no-CAS compatibility, exact memstore expiry preservation, lost-CAS with competing writes,
delete and RenewToken, hash-token/CtxStore, expired records, manual Migrate and response
error ordering, plus concurrent ReplaceKeys and sessions under -race. Preserve upstream
tests. Add cmd/rotation-demo/main.go using app.NewDemo and real HTTP cookie requests.
Its fresh .task-output/rotation.json reports profile="mira:1", token_unchanged=true,
set_cookie_on_read=0, stored_primary="blue", visits_after_write=2, logout_deleted=true.
The provided independent consumer also exercises the production API directly.
