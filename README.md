# gorilla/securecookie

![testing](https://github.com/gorilla/securecookie/actions/workflows/test.yml/badge.svg)
[![codecov](https://codecov.io/github/gorilla/securecookie/branch/main/graph/badge.svg)](https://codecov.io/github/gorilla/securecookie)
[![godoc](https://godoc.org/github.com/gorilla/securecookie?status.svg)](https://godoc.org/github.com/gorilla/securecookie)
[![sourcegraph](https://sourcegraph.com/github.com/gorilla/securecookie/-/badge.svg)](https://sourcegraph.com/github.com/gorilla/securecookie?badge)

![Gorilla Logo](https://github.com/gorilla/.github/assets/53367916/d92caabf-98e0-473e-bfbf-ab554ba435e5)

securecookie encodes and decodes authenticated and optionally encrypted
cookie values.

Secure cookies can't be forged, because their values are validated using HMAC.
When encrypted, the content is also inaccessible to malicious eyes. It is still
recommended that sensitive data not be stored in cookies, and that HTTPS be used
to prevent cookie [replay attacks](https://en.wikipedia.org/wiki/Replay_attack).

## Examples

To use it, first create a new SecureCookie instance:

```go
// Hash keys should be at least 32 bytes long
var hashKey = []byte("very-secret")
// Block keys should be 16 bytes (AES-128) or 32 bytes (AES-256) long.
// Shorter keys may weaken the encryption used.
var blockKey = []byte("a-lot-secret")
var s = securecookie.New(hashKey, blockKey)
```

The hashKey is required, used to authenticate the cookie value using HMAC.
It is recommended to use a key with 32 or 64 bytes.

The blockKey is optional, used to encrypt the cookie value -- set it to nil
to not use encryption. If set, the length must correspond to the block size
of the encryption algorithm. For AES, used by default, valid lengths are
16, 24, or 32 bytes to select AES-128, AES-192, or AES-256.

Strong keys can be created using the convenience function
`GenerateRandomKey()`. Note that keys created using `GenerateRandomKey()` are not
automatically persisted. New keys will be created when the application is
restarted, and previously issued cookies will not be able to be decoded.

Once a SecureCookie instance is set, use it to encode a cookie value:

```go
func SetCookieHandler(w http.ResponseWriter, r *http.Request) {
	value := map[string]string{
		"foo": "bar",
	}
	if encoded, err := s.Encode("cookie-name", value); err == nil {
		cookie := &http.Cookie{
			Name:  "cookie-name",
			Value: encoded,
			Path:  "/",
			Secure: true,
			HttpOnly: true,
		}
		http.SetCookie(w, cookie)
	}
}
```

Later, use the same SecureCookie instance to decode and validate a cookie
value:

```go
func ReadCookieHandler(w http.ResponseWriter, r *http.Request) {
	if cookie, err := r.Cookie("cookie-name"); err == nil {
		value := make(map[string]string)
		if err = s2.Decode("cookie-name", cookie.Value, &value); err == nil {
			fmt.Fprintf(w, "The value of foo is %q", value["foo"])
		}
	}
}
```

We stored a map[string]string, but secure cookies can hold any value that
can be encoded using `encoding/gob`. To store custom types, they must be
registered first using gob.Register(). For basic types this is not needed;
it works out of the box. An optional JSON encoder that uses `encoding/json` is
available for types compatible with JSON.

### Key Rotation
Rotating keys is an important part of any security strategy. The `EncodeMulti` and
`DecodeMulti` functions allow for multiple keys to be rotated in and out.
For example, let's take a system that stores keys in a map:

```go
// keys stored in a map will not be persisted between restarts
// a more persistent storage should be considered for production applications.
var cookies = map[string]*securecookie.SecureCookie{
	"previous": securecookie.New(
		securecookie.GenerateRandomKey(64),
		securecookie.GenerateRandomKey(32),
	),
	"current": securecookie.New(
		securecookie.GenerateRandomKey(64),
		securecookie.GenerateRandomKey(32),
	),
}
```

Using the current key to encode new cookies:
```go
func SetCookieHandler(w http.ResponseWriter, r *http.Request) {
	value := map[string]string{
		"foo": "bar",
	}
	if encoded, err := securecookie.EncodeMulti("cookie-name", value, cookies["current"]); err == nil {
		cookie := &http.Cookie{
			Name:  "cookie-name",
			Value: encoded,
			Path:  "/",
		}
		http.SetCookie(w, cookie)
	}
}
```

Later, decode cookies. Check against all valid keys:
```go
func ReadCookieHandler(w http.ResponseWriter, r *http.Request) {
	if cookie, err := r.Cookie("cookie-name"); err == nil {
		value := make(map[string]string)
		err = securecookie.DecodeMulti("cookie-name", cookie.Value, &value, cookies["current"], cookies["previous"])
		if err == nil {
			fmt.Fprintf(w, "The value of foo is %q", value["foo"])
		}
	}
}
```

Rotate the keys. This strategy allows previously issued cookies to be valid until the next rotation:
```go
func Rotate(newCookie *securecookie.SecureCookie) {
	cookies["previous"] = cookies["current"]
	cookies["current"] = newCookie
}
```

### Transactional decode with business validation

During the gob → JSON migration window you may need to keep the existing
Codec order while, *after* a cookie has already passed SecureCookie
authentication, additionally checking that its field structure fits the new
session object. `DecodeMulti` decodes directly into the caller's target, so a
Codec that fails mid-decode or a failed business check can leave partial
state in that target.

`DecodeMultiTransactional` is the transactional counterpart. It is generic
over the session type: `dst` must be a non-nil pointer to the session value
(`*Session`, where `Session` is a struct or other value type), and the
optional `validate` callback receives the per-attempt staging pointer
`*Session`:

```go
type Session struct {
	Theme string            `json:"theme"`
	Tags  []string          `json:"tags"`
	Attrs map[string]string `json:"attrs"`
}

var session Session
err := securecookie.DecodeMultiTransactional(
	"cookie-name",
	cookieValue,
	&session,                 // the only value the function ever publishes to
	func(staging *Session) error {
		if staging.Theme == "" {
			return errors.New("missing theme") // business rejection
		}
		return nil
	},
	cookies["gob-previous"], // real Codecs, tried in the existing order
	cookies["json-current"],
)
```

For every Codec attempt the function allocates a fresh zero-value `Session`
staging object and decodes into it. The caller's `session` is assigned the
staging value as a whole only after the Codec succeeds **and** the
validation callback returns `nil`.

- A normal Codec decode failure (authentication, decryption or
  deserialization) discards that attempt's staging object and the next Codec
  is tried in order. Partial writes from a failing Codec — including writes
  into nested maps or slices — never reach the target.
- If a Codec decodes successfully but `validate` returns an error, the
  sequence stops immediately with a `*TxValidationError` (its `Codec` field
  is the 1-based position of the rejecting Codec). Later Codecs are not
  called, so a business rejection is never backed up by another serializer.
  The callback error remains reachable via `errors.Is`/`errors.As` through
  `Unwrap`, but is not rendered into the error text.
- If every Codec fails at the Codec stage, the returned error is
  `*TxAllFailedError` with one sanitized `TxCodecFailure` per attempt. Each
  failure carries only the Codec position and a fixed class —
  `TxClassConfig` (usage/configuration), `TxClassDecode` (cookie could not be
  decoded/authenticated), or `TxClassInternal` — and the aggregate also
  implements the package `Error` taxonomy (`IsUsage`/`IsDecode`/
  `IsInternal`). Error and audit text never contains the original Codec
  error text or the cookie content.
- A nil target (or an empty Codec list) is rejected as a usage error before
  any Codec is invoked.

Restrictions on the validation callback:

- The callback runs synchronously against the private staging object. It
  must not retain the staging pointer, or any map/slice/pointer reachable
  from it, for use after the callback returns. On success the staging value
  is copied into the target with a plain assignment, so reference-typed
  fields are shared with the published session; a retained staging alias
  could mutate published state later.
- A panic from the callback is **not** recovered and propagates to the
  caller; because publication happens only after the callback returns
  normally, a panicked validation publishes nothing. Return an error (not a
  panic) for ordinary validation failures.

The existing `Encode`, `Decode`, `EncodeMulti` and `DecodeMulti` entry
points and their calling rules are unchanged; `DecodeMultiTransactional`
adds the staging/validation gate on top of the same real Codec pipeline.

## License

BSD licensed. See the LICENSE file for details.
