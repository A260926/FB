# go-imap

[![Go Reference](https://pkg.go.dev/badge/github.com/emersion/go-imap/v2.svg)](https://pkg.go.dev/github.com/emersion/go-imap/v2)

An [IMAP4rev2] library for Go.

> **Note**
> This is the README for go-imap v2. This new major version is still in
> development. For go-imap v1, see the [v1 branch].

## Usage

To add go-imap to your project, run:

    go get github.com/emersion/go-imap/v2

Documentation and examples for the module are available here:

- [Client docs]
- [Server docs]
- [CONTRIBUTING.md]

## Atomic batch import (MULTIAPPEND)

The optional `imapserver.SessionMultiAppend` interface lets a backend import
several messages in one `APPEND` command (RFC 3502). The extension is only
advertised when `imap.CapMultiAppend` is present in `Options.Caps` and the
authenticated session implements the interface; existing sessions and the
single-message `Append` path are unchanged.

```go
srv := imapserver.New(&imapserver.Options{
    Caps: imap.CapSet{
        imap.CapIMAP4rev1:   {},
        imap.CapMultiAppend: {},
    },
    NewSession: func(*imapserver.Conn) (imapserver.Session, *imapserver.GreetingData, error) {
        return backend.NewSession(), nil, nil
    },
})
```

Staged messages stay invisible to other connections until `Commit`, which
publishes the whole group atomically, assigns increasing UIDs in input order
and queues a single `EXISTS`. `Abort` discards an uncommitted group and is
idempotent. The application helper `app.ImportBatch` drives the transaction:

```go
data, err := app.ImportBatch(session, "INBOX", messages)
// data.UIDValidity and data.UIDs describe the ordered batch.
```

A runnable loopback program that imports the bundled fixtures and writes the
committed messages back as JSON lives in
[`examples/import_batch`](./examples/import_batch):

    go run ./examples/import_batch out/demo.json

See [`app/CONTRACT.md`](./app/CONTRACT.md) for the full wire and recovery
contract.

## Contributing

See [CONTRIBUTING.md] for contribution guidelines.

## License

MIT

[IMAP4rev2]: https://www.rfc-editor.org/rfc/rfc9051.html
[v1 branch]: https://github.com/emersion/go-imap/tree/v1
[Client docs]: https://pkg.go.dev/github.com/emersion/go-imap/v2/imapclient
[Server docs]: https://pkg.go.dev/github.com/emersion/go-imap/v2/imapserver
[CONTRIBUTING.md]: https://github.com/emersion/.github/blob/main/CONTRIBUTING.md
