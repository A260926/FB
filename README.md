# go-imap

[![godocs.io](https://godocs.io/github.com/emersion/go-imap?status.svg)](https://godocs.io/github.com/emersion/go-imap)
[![builds.sr.ht status](https://builds.sr.ht/~emersion/go-imap/commits/master.svg)](https://builds.sr.ht/~emersion/go-imap/commits/master?)

An [IMAP4rev1](https://tools.ietf.org/html/rfc3501) library written in Go. It
can be used to build a client and/or a server.

## Usage

### Client [![godocs.io](https://godocs.io/github.com/emersion/go-imap/client?status.svg)](https://godocs.io/github.com/emersion/go-imap/client)

```go
package main

import (
	"log"

	"github.com/emersion/go-imap/client"
	"github.com/emersion/go-imap"
)

func main() {
	log.Println("Connecting to server...")

	// Connect to server
	c, err := client.DialTLS("mail.example.org:993", nil)
	if err != nil {
		log.Fatal(err)
	}
	log.Println("Connected")

	// Don't forget to logout
	defer c.Logout()

	// Login
	if err := c.Login("username", "password"); err != nil {
		log.Fatal(err)
	}
	log.Println("Logged in")

	// List mailboxes
	mailboxes := make(chan *imap.MailboxInfo, 10)
	done := make(chan error, 1)
	go func () {
		done <- c.List("", "*", mailboxes)
	}()

	log.Println("Mailboxes:")
	for m := range mailboxes {
		log.Println("* " + m.Name)
	}

	if err := <-done; err != nil {
		log.Fatal(err)
	}

	// Select INBOX
	mbox, err := c.Select("INBOX", false)
	if err != nil {
		log.Fatal(err)
	}
	log.Println("Flags for INBOX:", mbox.Flags)

	// Get the last 4 messages
	from := uint32(1)
	to := mbox.Messages
	if mbox.Messages > 3 {
		// We're using unsigned integers here, only subtract if the result is > 0
		from = mbox.Messages - 3
	}
	seqset := new(imap.SeqSet)
	seqset.AddRange(from, to)

	messages := make(chan *imap.Message, 10)
	done = make(chan error, 1)
	go func() {
		done <- c.Fetch(seqset, []imap.FetchItem{imap.FetchEnvelope}, messages)
	}()

	log.Println("Last 4 messages:")
	for msg := range messages {
		log.Println("* " + msg.Envelope.Subject)
	}

	if err := <-done; err != nil {
		log.Fatal(err)
	}

	log.Println("Done!")
}
```

### Server [![godocs.io](https://godocs.io/github.com/emersion/go-imap/server?status.svg)](https://godocs.io/github.com/emersion/go-imap/server)

```go
package main

import (
	"log"

	"github.com/emersion/go-imap/server"
	"github.com/emersion/go-imap/backend/memory"
)

func main() {
	// Create a memory backend
	be := memory.New()

	// Create a new server
	s := server.New(be)
	s.Addr = ":1143"
	// Since we will use this server for testing only, we can allow plain text
	// authentication over unencrypted connections
	s.AllowInsecureAuth = true

	log.Println("Starting IMAP server at localhost:1143")
	if err := s.ListenAndServe(); err != nil {
		log.Fatal(err)
	}
}
```

You can now use `telnet localhost 1143` to manually connect to the server.

### NOTIFY (RFC 5465, restricted subset)

go-imap implements a deliberately small, explicit subset of the IMAP NOTIFY
extension (RFC 5465). It is **off by default** and is only advertised when the
server has `EnableNotify = true` **and** the backend implements
`backend.BackendUpdater` (the in-memory `backend/memory` backend does, and it
produces the updates for `APPEND`, `STORE`, `COPY` and `EXPUNGE` itself).

```go
s := server.New(be)
s.AllowInsecureAuth = true
s.EnableNotify = true // advertise NOTIFY and accept the command
s.Addr = ":1143"
log.Fatal(s.ListenAndServe())
```

The supported wire subset is:

* `NOTIFY NONE` and `NOTIFY SET [STATUS]`;
* exactly one `SELECTED` group and at most one `MAILBOXES` group;
* `SELECTED` always refers to the mailbox currently selected on the connection
  at delivery time, so the subscription keeps working after `SELECT`/`EXAMINE`
  switches;
* `MAILBOXES` takes one or more **exact** mailbox names: `*` and `%` are literal
  characters (no wildcard expansion), and names that do not exist at
  registration time are ignored; later creates/renames are not tracked;
* events are `NONE`, or the `MessageNew` + `MessageExpunge` pair optionally
  together with `FlagChange`;
* for `SELECTED` `MessageNew`, the only requestable FETCH attributes are `UID`
  and `FLAGS`.

Other selectors (`SELECTED-DELAYED`, `PERSONAL`, `INBOXES`, `SUBSCRIBED`,
`SUBTREE`), other events (`AnnotationChange`, `MailboxName`,
`SubscriptionChange`, ...) and other FETCH attributes are rejected with a
tagged `BAD` (or a parse error). `SELECTED-DELAYED`, `CONDSTORE` and `QRESYNC`
are intentionally not implemented. Connections that never send `NOTIFY` keep
the classic unilateral update behavior.

Notification projection follows the subset rules:

* selected mailbox, new message: untagged `EXISTS` with the current count,
  followed by the requested `FETCH` (UID/FLAGS);
* selected mailbox, flag change: untagged `FETCH (UID ... FLAGS (...))`;
* selected mailbox, expunge: untagged `EXPUNGE` with the current sequence
  number;
* non-selected mailboxes: an untagged `STATUS <name> (...)` — `MESSAGES` and
  `UIDNEXT` for new/expunged changes, the correct `UNSEEN` count for flag
  changes, and `UIDVALIDITY` (plus the requested counters) in the initial
  `STATUS` responses returned before the tagged `OK` of a `SET STATUS`.

A successful `SET` atomically replaces the previous preferences; a rejected
`SET` leaves the old preferences in place. A successful `SET` also processes
changes accumulated on the selected mailbox first (an implicit `NOOP`). The
same preferences apply while `IDLE` is active, and `NOTIFY NONE` stops all
further pushes, including during `IDLE`.

The typed client API is `Client.NotifySet` and `Client.NotifyNone`; unsolicited
`STATUS` notifications for `MAILBOXES` subscriptions arrive as
`*client.NotifyStatusUpdate` on `Client.Updates`, while selected-mailbox
events arrive as the usual `*client.MailboxUpdate` (`EXISTS`),
`*client.MessageUpdate` (`FETCH`) and `*client.ExpungeUpdate`:

```go
package main

import (
	"log"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/client"
)

func main() {
	c, err := client.Dial("localhost:1143")
	if err != nil {
		log.Fatal(err)
	}
	defer c.Logout()

	if err := c.Login("username", "password"); err != nil {
		log.Fatal(err)
	}
	if _, err := c.Select("INBOX", false); err != nil {
		log.Fatal(err)
	}

	updates := make(chan client.Update, 64)
	c.Updates = updates

	// Keep INBOX selected and also watch two exact other mailboxes.
	initial, err := c.NotifySet(&client.NotifyPreferences{
		Status: true, // ask for initial STATUS before the tagged OK
		Selected: &client.NotifySelected{
			Events: client.NotifyEvents{
				MessageNew:     true,
				MessageExpunge: true,
				FlagChange:     true,
			},
			NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
		},
		Mailboxes: &client.NotifyMailboxes{
			Names: []string{"Archive", "Other"},
			Events: client.NotifyEvents{
				MessageNew:     true,
				MessageExpunge: true,
				FlagChange:     true,
			},
		},
	})
	if err != nil {
		log.Fatal(err) // a rejected SET keeps the previous preferences
	}
	for _, st := range initial {
		log.Printf("initial STATUS %s: messages=%d uidnext=%d uidvalidity=%d",
			st.Name, st.Messages, st.UidNext, st.UidValidity)
	}

	for u := range updates {
		switch u := u.(type) {
		case *client.MailboxUpdate:
			log.Printf("INBOX exists: %d", u.Mailbox.Messages)
		case *client.MessageUpdate:
			log.Printf("INBOX FETCH seq=%d uid=%d flags=%v",
				u.Message.SeqNum, u.Message.Uid, u.Message.Flags)
		case *client.ExpungeUpdate:
			log.Printf("INBOX expunge seq=%d", u.SeqNum)
		case *client.NotifyStatusUpdate:
			log.Printf("other mailbox STATUS %s: %+v", u.Status.Name, u.Status)
		}
	}
}
```

## Extensions

Support for several IMAP extensions is included in go-imap itself. This
includes:

* [APPENDLIMIT](https://tools.ietf.org/html/rfc7889)
* [CHILDREN](https://tools.ietf.org/html/rfc3348)
* [ENABLE](https://tools.ietf.org/html/rfc5161)
* [IDLE](https://tools.ietf.org/html/rfc2177)
* [IMPORTANT](https://tools.ietf.org/html/rfc8457)
* [LITERAL+](https://tools.ietf.org/html/rfc7888)
* [MOVE](https://tools.ietf.org/html/rfc6851)
* [SASL-IR](https://tools.ietf.org/html/rfc4959)
* [SPECIAL-USE](https://tools.ietf.org/html/rfc6154)
* [UNSELECT](https://tools.ietf.org/html/rfc3691)
* [NOTIFY](https://tools.ietf.org/html/rfc5465) - restricted RFC 5465 subset (`SELECTED`/`MAILBOXES`, `MessageNew`/`MessageExpunge`/`FlagChange`), opt-in via `Server.EnableNotify`; see the [NOTIFY section](#notify-rfc-5465-restricted-subset)

Support for other extensions is provided via separate packages. See below.

## Extending go-imap

### Extensions

Commands defined in IMAP extensions are available in other packages. See [the
wiki](https://github.com/emersion/go-imap/wiki/Using-extensions#using-client-extensions)
to learn how to use them.

* [COMPRESS](https://github.com/emersion/go-imap-compress)
* [ID](https://github.com/ProtonMail/go-imap-id)
* [METADATA](https://github.com/emersion/go-imap-metadata)
* [NAMESPACE](https://github.com/foxcpp/go-imap-namespace)
* [QUOTA](https://github.com/emersion/go-imap-quota)
* [SORT and THREAD](https://github.com/emersion/go-imap-sortthread)
* [UIDPLUS](https://github.com/emersion/go-imap-uidplus)

### Server backends

* [Memory](https://github.com/emersion/go-imap/tree/master/backend/memory) (for testing)
* [Multi](https://github.com/emersion/go-imap-multi)
* [PGP](https://github.com/emersion/go-imap-pgp)
* [Proxy](https://github.com/emersion/go-imap-proxy)
* [Notmuch](https://github.com/stbenjam/go-imap-notmuch) - Experimental gateway for [Notmuch](https://notmuchmail.org/)

### Related projects

* [go-message](https://github.com/emersion/go-message) - parsing and formatting MIME and mail messages
* [go-msgauth](https://github.com/emersion/go-msgauth) - handle DKIM, DMARC and Authentication-Results
* [go-pgpmail](https://github.com/emersion/go-pgpmail) - decrypting and encrypting mails with OpenPGP
* [go-sasl](https://github.com/emersion/go-sasl) - sending and receiving SASL authentications
* [go-smtp](https://github.com/emersion/go-smtp) - building SMTP clients and servers

## License

MIT
