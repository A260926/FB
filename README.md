# Go RabbitMQ Client Library

[![amqp091-go](https://github.com/rabbitmq/amqp091-go/actions/workflows/tests.yml/badge.svg)](https://github.com/rabbitmq/amqp091-go/actions/workflows/tests.yml)
[![Go Reference](https://pkg.go.dev/badge/github.com/rabbitmq/amqp091-go.svg)](https://pkg.go.dev/github.com/rabbitmq/amqp091-go)
[![Go Report Card](https://goreportcard.com/badge/github.com/rabbitmq/amqp091-go)](https://goreportcard.com/report/github.com/rabbitmq/amqp091-go)

This is a Go AMQP 0.9.1 client maintained by the [RabbitMQ core team](https://github.com/rabbitmq).
It was [originally developed by Sean Treadway](https://github.com/streadway/amqp).

## Differences from streadway/amqp

Some things are different compared to the original client,
others haven't changed.

### Package Name

This library uses a different package name. If moving from `streadway/amqp`,
using an alias may reduce the number of changes needed:

``` go
amqp "github.com/rabbitmq/amqp091-go"
```

### License

This client uses the same 2-clause BSD license as the original project.

### Public API Evolution

 This client retains key API elements as practically possible.
 It is, however, open to reasonable breaking public API changes suggested by the community.
 We don't have the "no breaking public API changes ever" rule and fully recognize
 that a good client API evolves over time.


## Project Maturity

This project is based on a mature Go client that's been around for over a decade.


## Supported Go Versions

This client supports two most recent Go release series.


## Supported RabbitMQ Versions

This project supports RabbitMQ versions starting with `2.0` but primarily tested
against [currently supported RabbitMQ release series](https://www.rabbitmq.com/versions.html).

Some features and behaviours may be server version-specific.

## Goals

Provide a functional interface that closely represents the AMQP 0.9.1 model
targeted to RabbitMQ as a server. This includes the minimum necessary to
interact the semantics of the protocol.

## Non-goals

Things not intended to be supported.

  * AMQP Protocol negotiation for forward or backward compatibility.
    * 0.9.1 is stable and widely deployed.  AMQP 1.0 is a divergent
      specification (a different protocol) and belongs to a different library.
  * Anything other than PLAIN and EXTERNAL authentication mechanisms.
    * Keeping the mechanisms interface modular makes it possible to extend
      outside of this package.  If other mechanisms prove to be popular, then
      we would accept patches to include them in this package.
  * Support for [`basic.return` and `basic.ack` frame ordering](https://www.rabbitmq.com/confirms.html#when-publishes-are-confirmed).
    This client uses Go channels for certain protocol events and ordering between
    events sent to two different channels generally cannot be guaranteed.

## Usage

See the [_examples](_examples) subdirectory for simple producers and consumers executables.
If you have a use-case in mind which isn't well-represented by the examples,
please file an issue.

## Publisher Receipts (`PublishWithReceipt`)

`Channel.PublishWithReceipt` is a bounded, per-publish receipt API for
mandatory publishes. It sits on the same `Channel` and connection as the
existing `Publish` / `PublishWithDeferredConfirm` APIs — you do not need to
correlate `NotifyReturn` and `NotifyPublish` yourself.

```go
// Explicitly enable publisher confirms and bound the number of unsettled
// receipt publishes. maxInFlight must be a positive integer.
if err := ch.EnablePublishReceipts(16); err != nil {
    log.Fatal(err)
}

// Fixed semantics: mandatory=true, immediate=false.
receipt, err := ch.PublishWithReceipt(exchange, routingKey, Publishing{
    MessageId: businessID, // may be empty or repeated; it is not the correlation key
    Headers:   headers,     // the caller's map (and nested values/Body) is never modified
    Body:      body,
})
if err != nil {
    // ErrPublishReceiptsDisabled: EnablePublishReceipts was not called.
    // ErrPublishReceiptInFlightFull: bound reached; no frame was written and
    //   no publisher sequence number was consumed.
    // ErrPublishReceiptTokenReserved: Headers already contain
    //   x-client-publish-token.
    log.Fatal(err)
}

outcome, err := receipt.Wait(ctx) // canceling ctx stops only this wait
if err != nil {
    // ctx canceled / deadline; the receipt stays tracked and later waiters
    // still get the same terminal state.
    return err
}
switch outcome.Status {
case amqp091.ReceiptRouted:   // ack, no basic.return
case amqp091.ReceiptReturned: // token-matched basic.return followed by ack/nack
    // outcome.Acked preserves the real confirmation bit; outcome.Return keeps
    // ReplyCode/ReplyText, properties, Headers and Body.
case amqp091.ReceiptNacked:   // basic.nack, no basic.return
case amqp091.ReceiptUnknown:  // channel/connection ended or confirm generation
                              // reset before the confirm; a prior return is retained
}
```

### How correlation works

A `basic.return` frame carries no delivery tag, and the business
`MessageId` is allowed to be empty or duplicated, so returns cannot be
matched by return order or MessageId. Every actual `PublishWithReceipt`
attempt therefore generates a unique token and stores it in the reserved
header `x-client-publish-token` (on a private deep copy of the caller's
headers). The broker echoes the header on `basic.return`, and the tracker
matches the returned token back to the exact attempt. The token is bound to
the publisher confirm sequence number inside the channel's publish lock, so
ordinary `Publish` / `PublishWithDeferredConfirm` calls interleaved on the
same channel cannot cross-bind tokens and tags.

RabbitMQ sends the `basic.return` for a mandatory message before its
`basic.ack`/`basic.nack`; confirmations for different messages may arrive out
of order and `multiple=true` may cover a range. The tracker handles all of
that directly inside the existing `basic.return` / `basic.ack` /
`basic.nack` / shutdown dispatch chain — it never depends on external
notification channels that can lose events.

Each receipt settles exactly once, and every `Wait`/`Outcome` returns an
independent deep-copied snapshot, so mutating a result cannot affect another
reader. Slots are released when the receipt settles. When the channel or
connection closes before a confirmation, unsettled receipts become
`ReceiptUnknown` (with any already-seen return details retained); the same
happens to old receipts when the existing automatic-recovery path resets the
confirm sequence back to 1. Receipts belong to a generation: after a reset
the indexes start empty and the generation advances, so an old token can
never match a new publish. `Unknown` messages are never automatically
republished.

### Convention for legacy `NotifyReturn` listeners in receipt mode

When receipt mode is enabled with `EnablePublishReceipts`, the legacy
`Channel.NotifyReturn` fan-out uses a bounded, non-blocking policy:

* If a listener channel has room, returns are delivered in the same order and
  with the same content as before.
* If a listener channel buffer is full, that particular return is dropped
  for that listener (non-blocking `select` with `default`) and the drop is
  counted by `Channel.ReturnNotifyDropped()`. No unbounded background queue is
  created and a slow or absent reader can never block the AMQP receive loop.

This degradation affects **only** the legacy `NotifyReturn` listeners. The
internal receipt correlation still processes every `basic.return` and
confirmation directly, so receipt outcomes never lose a return because an
application stopped reading a `NotifyReturn` channel or never registered one.
When receipt mode is not enabled, `NotifyReturn` behavior is unchanged
(including the historical bounded blocking broadcast).

A runnable, RabbitMQ-free example with two publishes sharing one business
MessageId but ending `routed` vs `returned` lives in
`publish_receipts_example_test.go` and can be run with:

```sh
go test -run '^ExampleChannel_PublishWithReceipt_sameMessageID$' -v .
```

The framing-level coverage (`routing`, `mixed_confirms`, `shutdown`) is in
`publish_receipts_test.go`; it drives a real connection, frame decoding and
receipts over `net.Pipe` with an in-process protocol peer and needs no
RabbitMQ process.

## Documentation

 * [Godoc API reference](http://godoc.org/github.com/rabbitmq/amqp091-go)
 * [RabbitMQ tutorials in Go](https://github.com/rabbitmq/rabbitmq-tutorials/tree/main/go)

## Contributing

Pull requests are very much welcomed.  Create your pull request on a non-main
branch, make sure a test or example is included that covers your change, and
your commits represent coherent changes that include a reason for the change.

See [CONTRIBUTING.md](CONTRIBUTING.md) for more information.

## License

BSD 2 clause, see LICENSE for more details.
