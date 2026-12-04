// Command publish_receipts demonstrates PublishWithReceipt: two publishings
// share the same business MessageId, but one is routed to a queue and the
// other is returned unroutable. Their receipts distinguish the two without
// relying on MessageId or return ordering.
//
// The example is self-contained: it starts an in-process AMQP 0.9.1 peer (a
// protocol double, not RabbitMQ), and connects the client to it through a
// local net.Pipe socket. No RabbitMQ process, account or network access is
// required. Run it with:
//
//	go run ./_examples/publish_receipts
package main

import (
	"bufio"
	"context"
	"encoding/binary"
	"fmt"
	"io"
	"log"
	"net"
	"sync"
	"time"

	amqp "github.com/rabbitmq/amqp091-go"
)

// Frame type octets from the AMQP 0.9.1 specification.
const (
	frameMethod = 1
	frameHeader = 2
	frameBody   = 3
)

func main() {
	server, client := net.Pipe()
	defer server.Close()

	var wg sync.WaitGroup
	wg.Add(1)
	go func() {
		defer wg.Done()
		runPeer(server)
	}()

	conn, err := amqp.Open(client, amqp.Config{
		Locale:    "en_US",
		Heartbeat: 0,
		FrameSize: 4096,
		SASL:      []amqp.Authentication{&amqp.PlainAuth{Username: "guest", Password: "guest"}},
	})
	if err != nil {
		log.Fatalf("connect to local peer: %v", err)
	}
	defer conn.Close()

	ch, err := conn.Channel()
	if err != nil {
		log.Fatalf("open channel: %v", err)
	}
	defer ch.Close()

	if err := ch.EnablePublishReceipts(2); err != nil {
		log.Fatalf("enable receipts: %v", err)
	}

	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()

	// Same business ID, different routing outcomes.
	msg := amqp.Publishing{
		MessageId:   "same-id",
		ContentType: "text/plain",
		Headers:     amqp.Table{"witness": "first"},
		Body:        []byte("hello"),
	}

	routed, err := ch.PublishWithReceipt("orders", "orders.created", msg)
	if err != nil {
		log.Fatalf("publish routed: %v", err)
	}
	unroutable, err := ch.PublishWithReceipt("orders", "no-queue", msg)
	if err != nil {
		log.Fatalf("publish unroutable: %v", err)
	}

	routedRes, err := routed.Wait(ctx)
	if err != nil {
		log.Fatalf("wait routed: %v", err)
	}
	returnedRes, err := unroutable.Wait(ctx)
	if err != nil {
		log.Fatalf("wait unroutable: %v", err)
	}

	fmt.Printf("MessageId=%q token=%-4s status=%-8s ack=%v\n",
		msg.MessageId, routed.Token, routedRes.Status, routedRes.Ack)
	fmt.Printf("MessageId=%q token=%-4s status=%-8s ack=%v reason=%q\n",
		msg.MessageId, unroutable.Token, returnedRes.Status, returnedRes.Ack,
		returnedRes.Return.ReplyText)

	// Closing the connection also stops the peer and lets it exit cleanly.
	_ = conn.Close()
	wg.Wait()
}

// runPeer is the protocol double. It returns after the client closes the
// connection or the transport closes.
func runPeer(conn net.Conn) {
	rd := bufio.NewReader(conn)
	var writeM sync.Mutex
	writeFrame := func(typ uint8, channel uint16, payload []byte) error {
		writeM.Lock()
		defer writeM.Unlock()
		return encodeFrame(conn, typ, channel, payload)
	}

	// Protocol header: "AMQP" 0 0 9 1.
	var hdr [8]byte
	if _, err := io.ReadFull(rd, hdr[:]); err != nil {
		return
	}

	// connection.start: version 0-9, empty server-properties table,
	// mechanisms and locales as long strings.
	start := []byte{0, 9}
	start = append(start, 0, 0, 0, 0) // empty server-properties table
	start = appendLongstr(start, "PLAIN")
	start = appendLongstr(start, "en_US")
	if writeFrame(frameMethod, 0, methodPayload(10, 10, start)) != nil {
		return
	}
	if _, err := readFrame(rd); err != nil { // connection.start-ok
		return
	}

	// connection.tune: channel-max, frame-max, heartbeat.
	tune := make([]byte, 8)
	binary.BigEndian.PutUint16(tune[0:2], 2047)
	binary.BigEndian.PutUint32(tune[2:6], 131072)
	binary.BigEndian.PutUint16(tune[6:8], 0)
	if writeFrame(frameMethod, 0, methodPayload(10, 30, tune)) != nil {
		return
	}
	if _, err := readFrame(rd); err != nil { // connection.tune-ok
		return
	}
	if _, err := readFrame(rd); err != nil { // connection.open
		return
	}
	// connection.open-ok: an empty reserved short string.
	if writeFrame(frameMethod, 0, methodPayload(10, 41, []byte{0})) != nil {
		return
	}

	var tag uint64
	for {
		f, err := readFrame(rd)
		if err != nil {
			return
		}
		if f.typ != frameMethod {
			continue
		}
		class := binary.BigEndian.Uint16(f.payload[0:2])
		method := binary.BigEndian.Uint16(f.payload[2:4])
		args := f.payload[4:]
		switch {
		case class == 10 && method == 50: // connection.close
			_ = writeFrame(frameMethod, 0, methodPayload(10, 51, nil))
			return
		case class == 20 && method == 10: // channel.open
			_ = writeFrame(frameMethod, f.channel, methodPayload(20, 11, []byte{0, 0, 0, 0}))
		case class == 20 && method == 40: // channel.close
			_ = writeFrame(frameMethod, f.channel, methodPayload(20, 41, nil))
		case class == 85 && method == 10: // confirm.select
			_ = writeFrame(frameMethod, f.channel, methodPayload(85, 11, nil))
		case class == 60 && method == 40: // basic.publish
			exchange, key, _ := parseBasicPublish(args)
			h, err := readFrame(rd)
			if err != nil || h.typ != frameHeader {
				return
			}
			size := binary.BigEndian.Uint64(h.payload[4:12])
			var body []byte
			for uint64(len(body)) < size {
				bf, err := readFrame(rd)
				if err != nil || bf.typ != frameBody {
					return
				}
				body = append(body, bf.payload...)
			}
			tag++
			if len(key) >= 6 && key[:6] == "orders" {
				// Routed: ack only.
				_ = writeFrame(frameMethod, f.channel, methodPayload(60, 80, encodeAck(tag)))
				continue
			}
			// Unroutable: basic.return echoing the content header (and so the
			// receipt token), then the ack. As in RabbitMQ, the return precedes
			// the confirm.
			ret := encodeReturn(312, "NO_ROUTE", exchange, key)
			_ = writeFrame(frameMethod, f.channel, methodPayload(60, 50, ret))
			_ = writeFrame(frameHeader, f.channel, h.payload)
			_ = writeFrame(frameBody, f.channel, body)
			_ = writeFrame(frameMethod, f.channel, methodPayload(60, 80, encodeAck(tag)))
		}
	}
}

type rawFrame struct {
	typ     uint8
	channel uint16
	payload []byte
}

func encodeFrame(w io.Writer, typ uint8, channel uint16, payload []byte) error {
	var head [7]byte
	head[0] = typ
	binary.BigEndian.PutUint16(head[1:3], channel)
	binary.BigEndian.PutUint32(head[3:7], uint32(len(payload)))
	if _, err := w.Write(head[:]); err != nil {
		return err
	}
	if _, err := w.Write(payload); err != nil {
		return err
	}
	_, err := w.Write([]byte{0xCE})
	return err
}

func readFrame(r *bufio.Reader) (rawFrame, error) {
	var head [7]byte
	if _, err := io.ReadFull(r, head[:]); err != nil {
		return rawFrame{}, err
	}
	f := rawFrame{typ: head[0], channel: binary.BigEndian.Uint16(head[1:3])}
	f.payload = make([]byte, binary.BigEndian.Uint32(head[3:7]))
	if _, err := io.ReadFull(r, f.payload); err != nil {
		return rawFrame{}, err
	}
	if _, err := r.ReadByte(); err != nil { // frame-end
		return rawFrame{}, err
	}
	return f, nil
}

func methodPayload(class, method uint16, args []byte) []byte {
	p := make([]byte, 4, 4+len(args))
	binary.BigEndian.PutUint16(p[0:2], class)
	binary.BigEndian.PutUint16(p[2:4], method)
	return append(p, args...)
}

func encodeAck(tag uint64) []byte {
	p := make([]byte, 9)
	binary.BigEndian.PutUint64(p[0:8], tag)
	return p // trailing bit byte: multiple=false
}

func encodeReturn(code uint16, text, exchange, key string) []byte {
	p := make([]byte, 2, 16)
	binary.BigEndian.PutUint16(p, code)
	p = appendShortstr(p, text)
	p = appendShortstr(p, exchange)
	return appendShortstr(p, key)
}

func appendShortstr(b []byte, s string) []byte {
	b = append(b, byte(len(s)))
	return append(b, s...)
}

func appendLongstr(b []byte, s string) []byte {
	b = append(b, 0, 0, 0, byte(len(s)))
	return append(b, s...)
}

// parseBasicPublish reads reserved, exchange, routing key and the flag bits.
func parseBasicPublish(args []byte) (exchange, key string, bits uint8) {
	pos := 2 // reserved
	n := int(args[pos])
	exchange = string(args[pos+1 : pos+1+n])
	pos += 1 + n
	n = int(args[pos])
	key = string(args[pos+1 : pos+1+n])
	pos += 1 + n
	return exchange, key, args[pos]
}
