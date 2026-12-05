package amqp091

import (
	"bufio"
	"context"
	"fmt"
	"net"
	"time"
)

// ExampleChannel_PublishWithReceipt_sameMessageID demonstrates the receipt API
// with a single business MessageId shared by two publishes that end up with
// different outcomes: one is routed and acked, the other is mandatory-unroutable,
// returned with the reserved token header and then acked as Returned.
//
// The example runs an in-process AMQP protocol peer over net.Pipe (the same
// framing code the library tests use), so it needs no RabbitMQ process, account
// or network service. Run it with:
//
//	go test -run '^ExampleChannel_PublishWithReceipt_sameMessageID$' -v .
func ExampleChannel_PublishWithReceipt_sameMessageID() {
	server, client := net.Pipe()
	peer := newExampleReceiptPeer(server)
	defer peer.close()

	conn, err := Open(client, Config{
		SASL:      []Authentication{&PlainAuth{Username: "guest", Password: "guest"}},
		Heartbeat: 0,
	})
	if err != nil {
		panic(err)
	}
	defer func() { _ = conn.Close() }()

	ch, err := conn.Channel()
	if err != nil {
		panic(err)
	}
	if err := ch.EnablePublishReceipts(4); err != nil {
		panic(err)
	}

	ctx := context.Background()
	businessMessageID := "order-77"

	// First publish: the fake broker routes it and replies ack tag 1.
	routed, err := ch.PublishWithReceipt("", "orders.accepted", Publishing{
		MessageId: businessMessageID,
		Headers:   Table{"order": "77", "step": "accepted"},
		Body:      []byte("same-business-id-payload"),
	})
	if err != nil {
		panic(err)
	}
	pub1 := exampleWaitPublish(peer)
	if pub1.key != "orders.accepted" || pub1.token != routed.token {
		panic("peer did not decode the expected routed publish/token")
	}
	if err := peer.sendAck(1, 1, false); err != nil {
		panic(err)
	}
	out1, err := routed.Wait(ctx)
	if err != nil {
		panic(err)
	}
	fmt.Printf("MessageId=%s key=%s => %s (ack=%v)\n", businessMessageID, pub1.key, out1.Status, out1.Acked)

	// Second publish: identical business MessageId and body, but the fake
	// broker has no route: it sends basic.return echoing the token, then ack.
	returned, err := ch.PublishWithReceipt("", "orders.unroutable", Publishing{
		MessageId: businessMessageID,
		Headers:   Table{"order": "77", "step": "routing-check"},
		Body:      []byte("same-business-id-payload"),
	})
	if err != nil {
		panic(err)
	}
	pub2 := exampleWaitPublish(peer)
	if pub2.key != "orders.unroutable" || pub2.token == routed.token {
		panic("second publish token/key mismatch")
	}
	if err := peer.sendReturnOf(pub2, NoRoute, "NO_ROUTE"); err != nil {
		panic(err)
	}
	if err := peer.sendAck(1, 2, false); err != nil {
		panic(err)
	}
	out2, err := returned.Wait(ctx)
	if err != nil {
		panic(err)
	}
	fmt.Printf("MessageId=%s key=%s => %s (ack=%v, code=%d reason=%s)\n",
		businessMessageID, pub2.key, out2.Status, out2.Acked, out2.Return.ReplyCode, out2.Return.ReplyText)

	// Output:
	// MessageId=order-77 key=orders.accepted => routed (ack=true)
	// MessageId=order-77 key=orders.unroutable => returned (ack=true, code=312 reason=NO_ROUTE)
}

// newExampleReceiptPeer builds the same scripted framing peer used by the
// tests without a *testing.T.
func newExampleReceiptPeer(server net.Conn) *receiptPeer {
	p := &receiptPeer{
		conn: server,
		br:   bufio.NewReader(server),
		bw:   bufio.NewWriter(server),
		pubs: make(chan *receivedPublish, 16),
		done: make(chan struct{}),
	}
	p.rd = &reader{r: p.br}
	p.wr = &writer{w: p.bw}
	go p.serve()
	return p
}

func exampleWaitPublish(p *receiptPeer) *receivedPublish {
	select {
	case pub := <-p.pubs:
		return pub
	case <-time.After(5 * time.Second):
		panic(fmt.Sprintf("example peer did not receive publish: %v", p.peerErr()))
	}
}
