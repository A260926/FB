Gzip Handler
============

This is a tiny Go package which wraps HTTP handlers to transparently gzip the
response body, for clients which support it. Although it's usually simpler to
leave that to a reverse proxy (like nginx or Varnish), this package is useful
when that's undesirable.

## Install
```bash
go get -u github.com/NYTimes/gziphandler
```

## Usage

Call `GzipHandler` with any handler (an object which implements the
`http.Handler` interface), and it'll return a new handler which gzips the
response. For example:

```go
package main

import (
	"io"
	"net/http"
	"github.com/NYTimes/gziphandler"
)

func main() {
	withoutGz := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/plain")
		io.WriteString(w, "Hello, World")
	})

	withGz := gziphandler.GzipHandler(withoutGz)

	http.Handle("/", withGz)
	http.ListenAndServe("0.0.0.0:8000", nil)
}
```


## Documentation

The docs can be found at [godoc.org][docs], as usual.

## Representation-aware mode

When the same URL can be served as `identity` or `gzip`, the application's
strong ETag describes the *identity* bytes and must not be reused as a strong
validator for the gzip bytes. Opting into representation-aware mode makes the
middleware rewrite the validator and evaluate conditional requests against
the finally selected representation:

```go
wrapper, _ := gziphandler.GzipHandlerWithOpts(gziphandler.DerivedGzipETag())
// or: gziphandler.WeakGzipETag()
http.Handle("/", wrapper(handler))
```

* `DerivedGzipETag` derives a gzip-specific strong tag by inserting a suffix
  before the closing quote (`"v1"` becomes `"v1-gzip"`; customize with
  `GzipETagSuffix`). An `If-None-Match` naming the identity tag does not
  match it with strong comparison.
* `WeakGzipETag` downgrades the tag to a weak one (`"v1"` becomes `W/"v1"`),
  so `If-None-Match` on GET/HEAD keeps matching through weak comparison.

In this mode the middleware also:

* merges `Accept-Encoding` into `Vary` without overwriting existing values;
* evaluates `If-None-Match` against the finally selected representation and
  emits `304` with an empty body only after that selection is final — a
  response which falls back to identity (too small, unhandled content type,
  status without a body, existing `Content-Encoding`) keeps the identity tag
  and its conditional result;
* resolves HEAD requests from precomputed identity metadata supplied by the
  application through `SetResponseMetadata` (original length, content type,
  identity ETag), selecting the same representation a GET would without
  emitting a body; HEAD requests without metadata get a conservative identity
  response;
* never compresses range responses, preserving the application's
  `Content-Range`;
* forces the pending representation decision on `Flush`: with less than
  `MinSize` buffered and no `Content-Length`, the identity representation is
  committed and later writes pass through uncompressed.


## License

[Apache 2.0][license].




[docs]:     https://godoc.org/github.com/NYTimes/gziphandler
[license]:  https://github.com/NYTimes/gziphandler/blob/master/LICENSE
