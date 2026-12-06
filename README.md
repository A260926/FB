# melody

![Build Status](https://github.com/olahol/melody/actions/workflows/test.yml/badge.svg)
[![Codecov](https://img.shields.io/codecov/c/github/olahol/melody)](https://app.codecov.io/github/olahol/melody)
[![Go Report Card](https://goreportcard.com/badge/github.com/olahol/melody)](https://goreportcard.com/report/github.com/olahol/melody)
[![GoDoc](https://godoc.org/github.com/olahol/melody?status.svg)](https://godoc.org/github.com/olahol/melody)

> :notes: Minimalist websocket framework for Go.

Melody is websocket framework based on [github.com/gorilla/websocket](https://github.com/gorilla/websocket)
that abstracts away the tedious parts of handling websockets. It gets out of
your way so you can write real-time apps. Features include:

* [x] Clear and easy interface similar to `net/http` or Gin.
* [x] A simple way to broadcast to all or selected connected sessions.
* [x] Message buffers making concurrent writing safe.
* [x] Automatic handling of sending ping/pong heartbeats that timeout broken sessions.
* [x] Store data on sessions.

## Install

```bash
go get github.com/olahol/melody
```

## [Example: chat](https://github.com/olahol/melody/tree/master/examples/chat)

[![Chat](https://cdn.rawgit.com/olahol/melody/master/examples/chat/demo.gif "Demo")](https://github.com/olahol/melody/tree/master/examples/chat)

```go
package main

import (
	"net/http"

	"github.com/olahol/melody"
)

func main() {
	m := melody.New()

	http.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFile(w, r, "index.html")
	})

	http.HandleFunc("/ws", func(w http.ResponseWriter, r *http.Request) {
		m.HandleRequest(w, r)
	})

	m.HandleMessage(func(s *melody.Session, msg []byte) {
		m.Broadcast(msg)
	})

	http.ListenAndServe(":5000", nil)
}
```

## [Example: gophers](https://github.com/olahol/melody/tree/master/examples/gophers)

[![Gophers](https://cdn.rawgit.com/olahol/melody/master/examples/gophers/demo.gif "Demo")](https://github.com/olahol/melody/tree/master/examples/gophers)

```go
package main

import (
	"fmt"
	"net/http"
	"sync/atomic"

	"github.com/olahol/melody"
)

var idCounter atomic.Int64

func main() {
	m := melody.New()

	http.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFile(w, r, "index.html")
	})

	http.HandleFunc("/ws", func(w http.ResponseWriter, r *http.Request) {
		m.HandleRequest(w, r)
	})

	m.HandleConnect(func(s *melody.Session) {
		id := idCounter.Add(1)

		s.Set("id", id)

		s.Write([]byte(fmt.Sprintf("iam %d", id)))
	})

	m.HandleDisconnect(func(s *melody.Session) {
		if id, ok := s.Get("id"); ok {
			m.BroadcastOthers([]byte(fmt.Sprintf("dis %d", id)), s)
		}
	})

	m.HandleMessage(func(s *melody.Session, msg []byte) {
		if id, ok := s.Get("id"); ok {
			m.BroadcastOthers([]byte(fmt.Sprintf("set %d %s", id, msg)), s)
		}
	})

	http.ListenAndServe(":5000", nil)
}
```

### [More examples](https://github.com/olahol/melody/tree/master/examples)

## Coalesced broadcasts for device status

When a device-status page is fed by `Broadcast`, a slow connection can fill its
queue with a long tail of outdated states for the same device. The optional
keyed broadcast entry lets the caller supply a business key (for example
`device:42:status`):

```go
// High-frequency state push: pending same-key messages on each connection are
// replaced by the newest value instead of queueing every update.
m.BroadcastCoalesced("device:42:status", payload)

// Filtered / binary / deadline-aware variants follow the same naming as the
// regular broadcast API:
m.BroadcastCoalescedFilter("device:42:status", payload, func(s *melody.Session) bool {
    v, _ := s.Get("watch")
    return v == "device-page"
})
m.BroadcastBinaryCoalesced("device:42:status", binaryPayload)
m.BroadcastCoalescedWithDeadline("device:42:status", payload, 2*time.Second)
```

Semantics (per connection, independently):

* A same-key message that is still **waiting in the queue** replaces the
  previous waiting entry in place; the payload is copied, so mutating the
  caller's slice after the call cannot pollute the queue.
* Ordinary `Write`/`Broadcast` messages are **ordering barriers**. Merging only
  happens inside one ordered interval: `A1(key=A), A2(key=A), C(command), A3(key=A)`
  is delivered as `A2, C, A3` — the pre-barrier `A` values can never collapse
  across `C`.
* A message already popped by the write pump and being written to the network
  is owned by the writer and cannot be replaced.
* Queue capacity (`Config.MessageBufferSize`) counts messages actually
  waiting. The first same-key enqueue into a full queue can still fail with
  `ErrMessageBufferFull` (reported via `HandleError`); replacing an existing
  keyed entry uses no extra slot. Close/control frames are always enqueued and
  are never coalesced.
* `HandleSentMessage` / `HandleSentMessageBinary` fire only after a frame was
  successfully written; a replaced-away message never produces a sent callback.

This is a replaceable-state optimization, not a delivery guarantee: it does
not persist messages or replay them after disconnect. A runnable demo is in
[`demo/device_status`](demo/device_status) and the guarantees are covered by
`coalesce_test.go`.

## Documentation

[godoc.org/github.com/olahol/melody](https://godoc.org/github.com/olahol/melody)

## Contributors

<a href="https://github.com/olahol/melody/graphs/contributors">
	<img src="https://contrib.rocks/image?repo=olahol/melody" />
</a>

## FAQ

If you are getting a `403` when trying  to connect to your websocket you can [change allow all origin hosts](http://godoc.org/github.com/gorilla/websocket#hdr-Origin_Considerations):

```go
m := melody.New()
m.Upgrader.CheckOrigin = func(r *http.Request) bool { return true }
```
