package dbus

import (
	"bufio"
	"encoding/binary"
	"errors"
	"io"
	"unsafe"
)

var nativeEndian binary.ByteOrder

func detectEndianness() binary.ByteOrder {
	var x uint32 = 0x01020304
	if *(*byte)(unsafe.Pointer(&x)) == 0x01 {
		return binary.BigEndian
	}
	return binary.LittleEndian
}

func init() {
	nativeEndian = detectEndianness()
}

// readBufferSize is the size of the buffer that a genericTransport reads
// incoming messages through. Batching many small messages into a single read
// on the underlying connection keeps the per-message read overhead low.
const readBufferSize = 16 << 10

type genericTransport struct {
	io.ReadWriteCloser
	state *genericTransportState
}

// genericTransportState holds the read state of a genericTransport. It is
// shared by all copies of the transport and is only used by the goroutine
// reading messages, so it needs no locking.
type genericTransportState struct {
	br *bufio.Reader
	mr *messageReader
}

func newGenericTransport(conn io.ReadWriteCloser) genericTransport {
	return genericTransport{
		ReadWriteCloser: conn,
		state: &genericTransportState{
			br: bufio.NewReaderSize(conn, readBufferSize),
			mr: newMessageReader(),
		},
	}
}

func (t genericTransport) SendNullByte() error {
	_, err := t.Write([]byte{0})
	return err
}

func (t genericTransport) SupportsUnixFDs() bool {
	return false
}

func (t genericTransport) EnableUnixFDs() {}

func (t genericTransport) ReadMessage() (*Message, error) {
	return t.state.mr.decode(t.state.br, nil)
}

func (t genericTransport) SendMessage(msg *Message) error {
	fds, err := msg.CountFds()
	if err != nil {
		return err
	}
	if fds != 0 {
		return errors.New("dbus: unix fd passing not enabled")
	}
	return msg.EncodeTo(t, nativeEndian)
}
