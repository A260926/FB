# Client authentication context

The application assigns a non-secret byte label to one set of server-authentication
assumptions (trust anchors, verification callback policy and its generation).
Changing those assumptions requires a different label. The library neither hashes
configuration pointers nor sends this label on the wire. This is a new opt-in
misuse mitigation; the existing API does not promise automatic policy comparison.
Server-side caches and externally provisioned PSKs are outside this addition.

## Public API and lifetime

`int mbedtls_ssl_set_authentication_context(mbedtls_ssl_context *ssl,
const unsigned char *id, size_t len)` belongs in `include/mbedtls/ssl.h`.
Call it after client `mbedtls_ssl_setup` or `mbedtls_ssl_session_reset`, before
the first handshake attempt. A length of 1 through 32 copies exactly those bytes,
including zero bytes; NULL with zero length selects legacy/unbound mode. NULL
with a positive length, a non-NULL pointer with zero length, lengths over 32,
NULL/unconfigured/server contexts and calls after a handshake attempt starts
return `MBEDTLS_ERR_SSL_BAD_INPUT_DATA` without changing state. Repeated valid
calls before handshake replace the current label. Caller memory can immediately
be changed or freed. No concurrent mutation of a TLS context or its configuration
is supported or requested.

An imported candidate can be set before or after the label. Keep the existing
`mbedtls_ssl_set_session` success semantics: import does not compare labels.
The first `mbedtls_ssl_handshake`/`mbedtls_ssl_handshake_step` processing of the
ClientHello must reject a mismatch with `MBEDTLS_ERR_SSL_BAD_INPUT_DATA`, before
the send callback sees any bytes. The attempted handshake freezes the label,
including across WANT_READ/WANT_WRITE. Recover from failure by reset/free as for
other fatal handshake errors. Do not silently discard the candidate and proceed
with a full handshake. Binding status as well as length and bytes must match;
bound versus unbound is always a mismatch, in either direction.

Full handshakes stamp their selected label onto exported client sessions. TLS 1.3
tickets received after the handshake retain that handshake's binding. A resumed
connection and its later exported sessions retain the same binding. Calls after
handshake completion are rejected. Reset removes the connection label and any
pending candidate; it must not alter independently exported sessions. After reset
an unbound connection cannot import-and-use a bound candidate until rebound.

## Copying and persistence

`mbedtls_ssl_get_session`, the existing internal session-copy path,
`mbedtls_ssl_session_save` and `mbedtls_ssl_session_load` must preserve binding
status, length and bytes for TLS 1.2 and TLS 1.3. Respect the size-probe and short
buffer API and clean up a failed load so the object is reusable. Do not dump
native structs into the serialized format. Truncation, impossible lengths or an
incomplete binding must return an error rather than becoming an unbound session.
It is acceptable to change the format header and reject previous blobs with
`MBEDTLS_ERR_SSL_VERSION_MISMATCH`; alternatively previous blobs may load only as
explicitly unbound. Previously serialized unbound data may never acquire a label
by being imported into a bound connection. No stable byte offsets are prescribed.
Preserve server-side ticket/cache save-load use with unbound server sessions.

## Observable checks

Same label: real session-ID resumption in TLS 1.2 and ticket resumption in TLS 1.3,
verified by no new certificate callback calls and successful encrypted data in
both directions. Different labels and bound/unbound: fail before any client
output. Both setter/import orders, caller-buffer mutation, an invalid setter
between valid operations, post-start mutation and reset/rebind belong in the new
regressions. Test save/load plus session-copy ownership, truncated buffers and
reuse after a load failure. Keep the existing TLS 1.3 hostname mismatch guard;
matching labels do not override it. The legacy baseline must continue to run.

`examples/local_tls.*` is an provided local integration fixture, not an
upstream component or a replacement TLS engine. It generates a temporary key and
self-signed fixture certificate in memory, drives the real library through
nonblocking callbacks, and never writes the key or session secrets. The fixture
file selects both protocols. The target build compiles `examples/policy_demo.c`
with `CHECK_TARGET` to consume the new public API; this consumer is already
provided, while the implementation and `tests/auth_context_target.c` are absent.
Add `examples/context_usage.c` with its own main: use the same local fixture,
call the new API, assert a full handshake and same-label resumption, and print
`CONTEXT_USAGE_COMPLETE` only after both have succeeded.
