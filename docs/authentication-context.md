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
with `CHECK_TARGET` to consume the new public API (the task harness passes
`-DA4447_TARGET`, which `examples/policy_demo.c` maps to `CHECK_TARGET`).
The implementation lives in `include/mbedtls/ssl.h` and `library/ssl_tls.c`,
with the ClientHello gate in `library/ssl_client.c`; the C regression suite
is `tests/auth_context_target.c` (groups `binding`, `persistence`,
`lifecycle`). `examples/context_usage.c` has its own main: it uses the same
local fixture, calls the new API, asserts a full handshake and same-label
resumption for both TLS versions, and prints `CONTEXT_USAGE_COMPLETE` only
after both have succeeded. `bash task_support/run.sh target` builds and runs
all of the above and checks the policy transcript lines.

## Labels follow verification-policy generations

The label is the application's own name for one *generation* of server
authentication policy. A generation is the combination of:

- the trusted CA set (trust anchors / CA chain configured on the client);
- the certificate verification callback and any per-tenant verification logic;
- the policy version or configuration revision those inputs belong to.

The library does not hash configuration pointers, compare callback addresses or
evaluate trust itself; the application owns the mapping from policy state to
label bytes. A practical convention is a short, stable, length-prefixed tag such
as `tenant=<id>;policy=<n>` (at most 32 raw bytes; embedded NULs and arbitrary
binary are allowed because the length is explicit). The tag must change whenever
any input that could make a previously acceptable certificate no longer
acceptable changes — rotated or added/removed trust anchors, a changed verify
callback, a changed hostname/name policy or a policy revision bump. Reusing a
label across such a change silently re-enables the old binding; changing the
label is what makes old recovery credentials unusable under the new policy.

The lifecycle therefore follows the policy generation:

1. **Policy generation `g` is active.** Configure the client as usual and call
   `mbedtls_ssl_set_authentication_context(ssl, label_g, len)` after setup or
   reset, before the handshake. The first full handshake under `label_g` stamps
   `label_g` onto the exported client session, for both TLS 1.2 session IDs and
   TLS 1.3 tickets (including tickets delivered after the handshake).
2. **Recovery within the same generation.** Export, copy, save and load the
   session; import it on a new connection and set the same `label_g` (in either
   call order). ClientHello processing compares binding status, length and bytes
   and real resumption proceeds, with no new certificate callback. The hostname
   check and all other TLS verification remain fully in force; an equal label
   never bypasses them.
3. **Policy moves to generation `g+1`.** The application supplies `label_{g+1}`
   on new connections. A stored session bound to `label_g` imported there is
   rejected at ClientHello processing with `MBEDTLS_ERR_SSL_BAD_INPUT_DATA`
   before any handshake byte is sent; the library does not discard the candidate
   and fall back to a full handshake. The application treats this like any other
   fatal handshake error and resets or frees the context; the user then performs
   a fresh full handshake under the new policy, which stamps `label_{g+1}` onto
   new credentials.
4. **Reset and re-binding.** `mbedtls_ssl_session_reset()` clears the
   connection label and frozen state but never modifies exported
   `mbedtls_ssl_session` objects, so a saved credential still carries its
   original label. After reset the connection is unbound: importing a bound
   candidate is rejected until the application calls the setter again with the
   matching label. This is the intended "reset, then re-select policy" flow
   demonstrated by `examples/policy_demo.c`.

Compatibility boundary of the implemented format: the serialized session header
format flag includes an authentication-context bit, so blobs written by older
Mbed TLS builds fail header verification with
`MBEDTLS_ERR_SSL_VERSION_MISMATCH`. New blobs carry the binding as a
length-prefixed field in the common session header (one length byte plus the
raw label, length zero for unbound sessions) for both TLS 1.2 and TLS 1.3;
truncated buffers, lengths over 32 or an incomplete label return
`MBEDTLS_ERR_SSL_BAD_INPUT_DATA`. A session loaded as unbound (length zero) can
never acquire a label merely by being imported into a bound connection — the
ClientHello binding comparison rejects bound/unbound mismatches in both
directions. Callers that never invoke the setter keep the exact historical
resumption behavior, and server-side session cache/ticket serialization remains
unbound.
