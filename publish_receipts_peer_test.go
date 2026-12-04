package amqp091

import (
	"bufio"
	"fmt"
	"io"
	"net"
	"sync"
	"testing"
	"time"
)

// fakeBroker is a minimal local AMQP 0.9.1 peer. It performs the connection
// handshake, opens channels, answers confirm.select, and decodes basic.publish
// (method, content header and body) from the client. It never connects to a
// real RabbitMQ instance.
type fakeBroker struct {
	t      *testing.T
	server net.Conn
	client net.Conn

	frames *reader

	writeM sync.Mutex // serializes single frame writes on the wire
	seqM   sync.Mutex // serializes whole content sequences and responses

	mu       sync.Mutex
	channels map[uint16]*fakeChannel

	done chan struct{}
}

type fakePublish struct {
	Channel    uint16
	Exchange   string
	RoutingKey string
	Mandatory  bool
	Immediate  bool
	Props      properties
	Body       []byte
}

type fakeChannel struct {
	mu      sync.Mutex
	confirm bool
	pubs    []fakePublish
}

func newFakeBroker(t *testing.T) *fakeBroker {
	server, client := net.Pipe()
	return &fakeBroker{
		t:        t,
		server:   server,
		client:   client,
		frames:   &reader{r: bufio.NewReader(server)},
		channels: make(map[uint16]*fakeChannel),
		done:     make(chan struct{}),
	}
}

// Open performs the client side of the handshake against the fake peer.
func (b *fakeBroker) Open(config Config) (*Connection, error) {
	return Open(b.client, config)
}

// Run drives the broker until the transport closes. Start it in a goroutine
// before calling Open on the client side.
func (b *fakeBroker) Run() {
	defer close(b.done)

	if err := b.expectProtocolHeader(); err != nil {
		return
	}
	if err := b.send(&methodFrame{ChannelId: 0, Method: &connectionStart{
		VersionMajor: 0,
		VersionMinor: 9,
		ServerProperties: Table{
			"capabilities": Table{
				serverCapabilityPublisherConfirms:    true,
				serverCapabilityBasicNack:            true,
				serverCapabilityConsumerCancelNotify: true,
			},
		},
		Mechanisms: "PLAIN",
		Locales:    "en_US",
	}}); err != nil {
		return
	}

	if _, err := b.frames.ReadFrame(); err != nil { // connection.start-ok
		return
	}
	if err := b.send(&methodFrame{ChannelId: 0, Method: &connectionTune{
		ChannelMax: 2047,
		FrameMax:   131072,
		Heartbeat:  0,
	}}); err != nil {
		return
	}
	if _, err := b.frames.ReadFrame(); err != nil { // connection.tune-ok
		return
	}
	if _, err := b.frames.ReadFrame(); err != nil { // connection.open
		return
	}
	if err := b.send(&methodFrame{ChannelId: 0, Method: &connectionOpenOk{}}); err != nil {
		return
	}

	for {
		f, err := b.frames.ReadFrame()
		if err != nil {
			return
		}
		if err := b.handle(f); err != nil {
			return
		}
	}
}

func (b *fakeBroker) expectProtocolHeader() error {
	var scratch [8]byte
	_, err := io.ReadFull(b.frames.r, scratch[:])
	return err
}

// send writes one frame. Callers that write more than one logically related
// frame take seqM around the whole group.
func (b *fakeBroker) send(f frame) error {
	b.writeM.Lock()
	defer b.writeM.Unlock()
	return f.write(b.server)
}

func (b *fakeBroker) sendMethod(channel uint16, method message) error {
	b.seqM.Lock()
	defer b.seqM.Unlock()
	return b.send(&methodFrame{ChannelId: channel, Method: method})
}

func (b *fakeBroker) handle(f frame) error {
	mf, ok := f.(*methodFrame)
	if !ok {
		return nil
	}
	switch m := mf.Method.(type) {
	case *channelOpen:
		b.channel(mf.ChannelId) // register
		return b.sendMethod(mf.ChannelId, &channelOpenOk{})
	case *channelClose:
		return b.sendMethod(mf.ChannelId, &channelCloseOk{})
	case *confirmSelect:
		ch := b.channel(mf.ChannelId)
		ch.mu.Lock()
		ch.confirm = true
		ch.mu.Unlock()
		return b.sendMethod(mf.ChannelId, &confirmSelectOk{})
	case *basicPublish:
		return b.readPublish(mf.ChannelId, m)
	case *connectionClose:
		_ = b.sendMethod(0, &connectionCloseOk{})
		return io.EOF
	}
	return nil
}

func (b *fakeBroker) channel(id uint16) *fakeChannel {
	b.mu.Lock()
	defer b.mu.Unlock()
	ch := b.channels[id]
	if ch == nil {
		ch = &fakeChannel{}
		b.channels[id] = ch
	}
	return ch
}

func (b *fakeBroker) readPublish(channel uint16, m *basicPublish) error {
	hf, err := b.frames.ReadFrame()
	if err != nil {
		return err
	}
	header, ok := hf.(*headerFrame)
	if !ok {
		return fmt.Errorf("expected content header, got %T", hf)
	}
	var body []byte
	for uint64(len(body)) < header.Size {
		bf, err := b.frames.ReadFrame()
		if err != nil {
			return err
		}
		bod, ok := bf.(*bodyFrame)
		if !ok {
			return fmt.Errorf("expected body frame, got %T", bf)
		}
		body = append(body, bod.Body...)
	}
	pub := fakePublish{
		Channel:    channel,
		Exchange:   m.Exchange,
		RoutingKey: m.RoutingKey,
		Mandatory:  m.Mandatory,
		Immediate:  m.Immediate,
		Props:      header.Properties,
		Body:       body,
	}
	ch := b.channel(channel)
	ch.mu.Lock()
	ch.pubs = append(ch.pubs, pub)
	ch.mu.Unlock()
	b.t.Logf("broker saw publish ch=%d exchange=%q key=%q mandatory=%v immediate=%v messageId=%q token=%v body=%q",
		channel, pub.Exchange, pub.RoutingKey, pub.Mandatory, pub.Immediate, pub.Props.MessageId,
		pub.Props.Headers[PublishReceiptTokenHeader], string(pub.Body))
	return nil
}

// publishes returns a snapshot of the publishes seen on a channel.
func (b *fakeBroker) publishes(channel uint16) []fakePublish {
	ch := b.channel(channel)
	ch.mu.Lock()
	defer ch.mu.Unlock()
	out := make([]fakePublish, len(ch.pubs))
	copy(out, ch.pubs)
	return out
}

// sendReturn emits a basic.return for the given publish, echoing the headers
// (including the token) and body the client sent.
func (b *fakeBroker) sendReturn(p fakePublish, code uint16, text string) error {
	b.seqM.Lock()
	defer b.seqM.Unlock()
	msg := &basicReturn{
		ReplyCode:  code,
		ReplyText:  text,
		Exchange:   p.Exchange,
		RoutingKey: p.RoutingKey,
		Properties: p.Props,
		Body:       append([]byte(nil), p.Body...),
	}
	if err := b.send(&methodFrame{ChannelId: p.Channel, Method: msg}); err != nil {
		return err
	}
	class, _ := msg.id()
	return b.sendSequenceLocked(p.Channel, class, msg.Properties, msg.Body)
}

// sendReturnHeaders emits a basic.return with caller-supplied headers and a
// caller-supplied body, used to drive unfamiliar or token-less returns.
func (b *fakeBroker) sendReturnHeaders(channel uint16, exchange, key string, props properties, body []byte, code uint16, text string) error {
	b.seqM.Lock()
	defer b.seqM.Unlock()
	msg := &basicReturn{
		ReplyCode:  code,
		ReplyText:  text,
		Exchange:   exchange,
		RoutingKey: key,
		Properties: props,
		Body:       body,
	}
	if err := b.send(&methodFrame{ChannelId: channel, Method: msg}); err != nil {
		return err
	}
	class, _ := msg.id()
	return b.sendSequenceLocked(channel, class, msg.Properties, msg.Body)
}

func (b *fakeBroker) sendAck(channel uint16, tag uint64, multiple bool) error {
	return b.sendMethod(channel, &basicAck{DeliveryTag: tag, Multiple: multiple})
}

// sendSequenceLocked writes the header and body frames that follow a content
// method. Caller holds seqM.
func (b *fakeBroker) sendSequenceLocked(channel, class uint16, props properties, body []byte) error {
	if err := b.send(&headerFrame{
		ChannelId:  channel,
		ClassId:    class,
		Size:       uint64(len(body)),
		Properties: props,
	}); err != nil {
		return err
	}
	const chunk = 4096
	for i := 0; i < len(body); i += chunk {
		j := i + chunk
		if j > len(body) {
			j = len(body)
		}
		if err := b.send(&bodyFrame{ChannelId: channel, Body: body[i:j]}); err != nil {
			return err
		}
	}
	return nil
}

func (b *fakeBroker) sendNack(channel uint16, tag uint64, multiple bool) error {
	return b.sendMethod(channel, &basicNack{DeliveryTag: tag, Multiple: multiple})
}

func (b *fakeBroker) sendChannelClose(channel uint16, code uint16, text string) error {
	return b.sendMethod(channel, &channelClose{ReplyCode: code, ReplyText: text})
}

// closeTransport tears down the fake peer's side of the socket.
func (b *fakeBroker) closeTransport() { _ = b.server.Close() }

// waitForPublish polls until the broker has seen n publishes on the channel.
func (b *fakeBroker) waitForPublish(channel uint16, n int) []fakePublish {
	b.t.Helper()
	deadline := time.Now().Add(5 * time.Second)
	for time.Now().Before(deadline) {
		pubs := b.publishes(channel)
		if len(pubs) >= n {
			return pubs
		}
		time.Sleep(time.Millisecond)
	}
	b.t.Fatalf("timed out waiting for %d publishes on channel %d (saw %d)", n, channel, len(b.publishes(channel)))
	return nil
}

// waitFrame returns the next frame the broker reads.
func (b *fakeBroker) waitFrame() (frame, error) { return b.frames.ReadFrame() }
