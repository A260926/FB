package noise

import (
	"bytes"
	"encoding/binary"
	"errors"
	"testing"
)

// datagramTestRNG is a deterministic byte-at-a-time entropy source used to
// drive the handshake. It never touches an OS random source, so the tests are
// fully reproducible and in-memory.
type datagramTestRNG struct {
	next byte
}

func (r *datagramTestRNG) Read(p []byte) (int, error) {
	for i := range p {
		p[i] = r.next
		r.next++
	}
	return len(p), nil
}

type datagramPair struct {
	initiator *DatagramTransport
	responder *DatagramTransport

	// CipherStates as returned by the handshake, retained to verify that
	// the transport does not consume or advance the sequential states.
	initiatorI2R *CipherState
	initiatorR2I *CipherState
	responderI2R *CipherState
	responderR2I *CipherState
}

// newXXDatagramPair completes a real Noise XX handshake with fixed test
// entropy and connects two DatagramTransports around the resulting direction
// keys. It uses the actual handshake machinery, not directly constructed
// symmetric keys.
func newXXDatagramPair(t *testing.T, seedInitiator, seedResponder byte) *datagramPair {
	t.Helper()

	cs := NewCipherSuite(DH25519, CipherChaChaPoly, HashSHA256)
	rngI := &datagramTestRNG{next: seedInitiator}
	rngR := &datagramTestRNG{next: seedResponder}

	staticI, err := cs.GenerateKeypair(rngI)
	if err != nil {
		t.Fatalf("generate initiator static key: %v", err)
	}
	staticR, err := cs.GenerateKeypair(rngR)
	if err != nil {
		t.Fatalf("generate responder static key: %v", err)
	}

	hsI, err := NewHandshakeState(Config{
		CipherSuite:   cs,
		Random:        rngI,
		Pattern:       HandshakeXX,
		Initiator:     true,
		StaticKeypair: staticI,
	})
	if err != nil {
		t.Fatalf("new initiator handshake: %v", err)
	}
	hsR, err := NewHandshakeState(Config{
		CipherSuite:   cs,
		Random:        rngR,
		Pattern:       HandshakeXX,
		StaticKeypair: staticR,
	})
	if err != nil {
		t.Fatalf("new responder handshake: %v", err)
	}

	// -> e
	msg, _, _, err := hsI.WriteMessage(nil, nil)
	if err != nil {
		t.Fatalf("initiator XX message 1: %v", err)
	}
	if _, _, _, err := hsR.ReadMessage(nil, msg); err != nil {
		t.Fatalf("responder read XX message 1: %v", err)
	}

	// <- e, dhee, s, dhse
	msg, _, _, err = hsR.WriteMessage(nil, nil)
	if err != nil {
		t.Fatalf("responder XX message 2: %v", err)
	}
	if _, _, _, err := hsI.ReadMessage(nil, msg); err != nil {
		t.Fatalf("initiator read XX message 2: %v", err)
	}

	// -> s, dhse
	msg, csI0, csI1, err := hsI.WriteMessage(nil, nil)
	if err != nil {
		t.Fatalf("initiator XX message 3: %v", err)
	}
	_, csR0, csR1, err := hsR.ReadMessage(nil, msg)
	if err != nil {
		t.Fatalf("responder read XX message 3: %v", err)
	}
	if csI0 == nil || csI1 == nil || csR0 == nil || csR1 == nil {
		t.Fatalf("handshake did not produce transport keys")
	}

	i, err := NewDatagramTransport(true, csI0, csI1)
	if err != nil {
		t.Fatalf("new initiator transport: %v", err)
	}
	r, err := NewDatagramTransport(false, csR0, csR1)
	if err != nil {
		t.Fatalf("new responder transport: %v", err)
	}

	return &datagramPair{
		initiator:    i,
		responder:    r,
		initiatorI2R: csI0,
		initiatorR2I: csI1,
		responderI2R: csR0,
		responderR2I: csR1,
	}
}

func datagramMustSend(t *testing.T, transport *DatagramTransport, plaintext string) []byte {
	t.Helper()
	packet, err := transport.Send([]byte(plaintext))
	if err != nil {
		t.Fatalf("send %q: %v", plaintext, err)
	}
	return packet
}

func datagramMustReceive(t *testing.T, transport *DatagramTransport, packet []byte) string {
	t.Helper()
	plaintext, err := transport.Receive(packet)
	if err != nil {
		t.Fatalf("receive: %v", err)
	}
	return string(plaintext)
}

func datagramExpectError(t *testing.T, err, want error, what string) {
	t.Helper()
	if !errors.Is(err, want) {
		t.Fatalf("%s: got error %v, want %v", what, err, want)
	}
}

func datagramCopy(packet []byte) []byte {
	out := make([]byte, len(packet))
	copy(out, packet)
	return out
}

// datagramControlFor builds a control payload with an arbitrary target for
// negative tests; the real sender only ever authorizes the next epoch.
func datagramControlFor(target uint32) []byte {
	payload := make([]byte, len(datagramControlMagic)+4)
	copy(payload, datagramControlMagic[:])
	binary.BigEndian.PutUint32(payload[len(datagramControlMagic):], target)
	return payload
}

func TestDatagramTransportFromXXHandshake(t *testing.T) {
	p := newXXDatagramPair(t, 1, 41)

	if p.initiator.IsInitiator() != true || p.responder.IsInitiator() != false {
		t.Fatalf("initiator/responder roles are not represented")
	}
	if p.initiator.SendDirection() != DirectionInitiatorToResponder {
		t.Fatalf("initiator send direction = %d", p.initiator.SendDirection())
	}
	if p.initiator.ReceiveDirection() != DirectionResponderToInitiator {
		t.Fatalf("initiator receive direction = %d", p.initiator.ReceiveDirection())
	}
	if p.responder.SendDirection() != DirectionResponderToInitiator {
		t.Fatalf("responder send direction = %d", p.responder.SendDirection())
	}
	if p.responder.ReceiveDirection() != DirectionInitiatorToResponder {
		t.Fatalf("responder receive direction = %d", p.responder.ReceiveDirection())
	}
	if p.initiator.SessionID() != p.responder.SessionID() {
		t.Fatalf("peers derived different session identifiers")
	}
	if p.initiator.SendEpoch() != 0 || p.initiator.ReceiveEpoch() != 0 {
		t.Fatalf("transports did not start at epoch 0")
	}

	// Both directions work, and the directional keys are not interchangeable.
	if got := datagramMustReceive(t, p.responder, datagramMustSend(t, p.initiator, "initiator-hello")); got != "initiator-hello" {
		t.Fatalf("initiator->responder payload = %q", got)
	}
	if got := datagramMustReceive(t, p.initiator, datagramMustSend(t, p.responder, "responder-hello")); got != "responder-hello" {
		t.Fatalf("responder->initiator payload = %q", got)
	}

	// The transport must not mutate the sequential CipherStates handed to
	// it: their nonces stay untouched and ordered encryption still works.
	if n := p.initiatorI2R.Nonce(); n != 0 {
		t.Fatalf("transport advanced the sequential nonce to %d", n)
	}
	msg, err := p.initiatorI2R.Encrypt(nil, nil, []byte("ordered"))
	if err != nil {
		t.Fatalf("sequential encrypt after handshake: %v", err)
	}
	plain, err := p.responderI2R.Decrypt(nil, nil, msg)
	if err != nil {
		t.Fatalf("sequential decrypt after handshake: %v", err)
	}
	if string(plain) != "ordered" {
		t.Fatalf("sequential payload = %q", plain)
	}
}

func TestDatagramTransportOutOfOrderDelivery(t *testing.T) {
	p := newXXDatagramPair(t, 2, 42)

	payloads := []string{"zero", "one", "two", "three", "four", "five"}
	packets := make([][]byte, len(payloads))
	for i, payload := range payloads {
		packets[i] = datagramMustSend(t, p.initiator, payload)
	}

	order := []int{3, 0, 5, 1, 4, 2}
	for _, idx := range order {
		got := datagramMustReceive(t, p.responder, packets[idx])
		if got != payloads[idx] {
			t.Fatalf("out-of-order packet %d delivered %q, want %q", idx, got, payloads[idx])
		}
	}
}

func TestDatagramTransportReplayRejection(t *testing.T) {
	p := newXXDatagramPair(t, 3, 43)

	p0 := datagramMustSend(t, p.initiator, "zero")
	p1 := datagramMustSend(t, p.initiator, "one")

	if got := datagramMustReceive(t, p.responder, p0); got != "zero" {
		t.Fatalf("first delivery = %q", got)
	}
	_, err := p.responder.Receive(p0)
	datagramExpectError(t, err, ErrDatagramReplay, "duplicate sequence 0")

	if got := datagramMustReceive(t, p.responder, p1); got != "one" {
		t.Fatalf("delivery of sequence 1 = %q", got)
	}
	_, err = p.responder.Receive(p1)
	datagramExpectError(t, err, ErrDatagramReplay, "duplicate sequence 1")

	// A bit-flipped copy of an unseen packet must fail authentication and
	// must not advance the window; the original remains acceptable.
	p2 := datagramMustSend(t, p.initiator, "two")
	tampered := datagramCopy(p2)
	tampered[len(tampered)-1] ^= 0x80
	_, err = p.responder.Receive(tampered)
	datagramExpectError(t, err, ErrDatagramAuthentication, "tampered packet")
	if got := datagramMustReceive(t, p.responder, p2); got != "two" {
		t.Fatalf("original packet after tampered copy = %q", got)
	}
}

func TestDatagramTransportReplayWindowCrossesWords(t *testing.T) {
	p := newXXDatagramPair(t, 4, 44)

	const count = 320
	packets := make([][]byte, count)
	for i := 0; i < count; i++ {
		packets[i] = datagramMustSend(t, p.initiator, "payload")
	}

	// Jump far ahead first so the window is anchored at 200.
	if got := datagramMustReceive(t, p.responder, packets[200]); got != "payload" {
		t.Fatalf("anchor delivery = %q", got)
	}

	// 73 is 127 behind 200: the last slot in the 128-bit window and in
	// the second 64-bit word. 72 is exactly 128 behind and must be out.
	if got := datagramMustReceive(t, p.responder, packets[73]); got != "payload" {
		t.Fatalf("edge-of-window delivery = %q", got)
	}
	_, err := p.responder.Receive(packets[72])
	datagramExpectError(t, err, ErrDatagramReplay, "sequence exactly 128 behind")

	// 136 and 135 cross the 64-bit word boundary from the other side.
	datagramMustReceive(t, p.responder, packets[136])
	datagramMustReceive(t, p.responder, packets[135])
	_, err = p.responder.Receive(packets[71])
	datagramExpectError(t, err, ErrDatagramReplay, "sequence 129 behind after word crossings")

	_, err = p.responder.Receive(packets[136])
	datagramExpectError(t, err, ErrDatagramReplay, "duplicate across words")

	// Advancing by more than a full word discards the old bitmap entirely.
	datagramMustReceive(t, p.responder, packets[299])
	datagramMustReceive(t, p.responder, packets[172])
	_, err = p.responder.Receive(packets[171])
	datagramExpectError(t, err, ErrDatagramReplay, "sequence 128 behind after far advance")
}

func TestDatagramTransportForgedPacketsDoNotAdvanceState(t *testing.T) {
	p := newXXDatagramPair(t, 5, 45)

	packets := make([][]byte, 20)
	for i := range packets {
		packets[i] = datagramMustSend(t, p.initiator, "payload")
	}

	datagramMustReceive(t, p.responder, packets[19])

	// A forged header claiming a very large sequence number must not be
	// authenticated, and must not push the window forward.
	forgedSeq := datagramCopy(packets[10])
	binary.BigEndian.PutUint64(forgedSeq[datagramOffsetSequence:datagramOffsetSequence+8], MaxNonce)
	_, err := p.responder.Receive(forgedSeq)
	datagramExpectError(t, err, ErrDatagramAuthentication, "forged huge sequence")
	if got := datagramMustReceive(t, p.responder, packets[10]); got != "payload" {
		t.Fatalf("legitimate packet after forged sequence = %q", got)
	}

	// 2^64-1 is reserved for rekeys and rejected from the header outright.
	reserved := datagramCopy(packets[11])
	binary.BigEndian.PutUint64(reserved[datagramOffsetSequence:datagramOffsetSequence+8], ^uint64(0))
	_, err = p.responder.Receive(reserved)
	datagramExpectError(t, err, ErrDatagramMaxNonce, "reserved sequence")

	// Bad AEAD tag.
	badTag := datagramCopy(packets[11])
	badTag[len(badTag)-1] ^= 0x01
	_, err = p.responder.Receive(badTag)
	datagramExpectError(t, err, ErrDatagramAuthentication, "bad tag")
	datagramMustReceive(t, p.responder, packets[11])

	// Wrong session, from a second independent handshake.
	other := newXXDatagramPair(t, 6, 46)
	foreign := datagramMustSend(t, other.initiator, "foreign")
	_, err = p.responder.Receive(foreign)
	datagramExpectError(t, err, ErrDatagramSession, "foreign session")

	// Wrong direction: the initiator's packet presented to the initiator.
	_, err = p.initiator.Receive(packets[12])
	datagramExpectError(t, err, ErrDatagramDirection, "packet sent in the wrong direction")

	// Invalid fixed header fields.
	badVersion := datagramCopy(packets[12])
	badVersion[datagramOffsetVersion] = 0x7f
	_, err = p.responder.Receive(badVersion)
	datagramExpectError(t, err, ErrDatagramVersion, "bad version")

	badKind := datagramCopy(packets[12])
	badKind[datagramOffsetKind] = 0x7f
	_, err = p.responder.Receive(badKind)
	datagramExpectError(t, err, ErrDatagramKind, "unknown kind")

	tooShort := datagramCopy(packets[12])[:DatagramHeaderLen-1]
	_, err = p.responder.Receive(tooShort)
	datagramExpectError(t, err, ErrDatagramTooShort, "truncated header")

	// The legitimate packet is still acceptable, so no forged attempt
	// moved the receive state.
	if got := datagramMustReceive(t, p.responder, packets[12]); got != "payload" {
		t.Fatalf("legitimate packet after forged attempts = %q", got)
	}
}

func TestDatagramTransportPayloadLimit(t *testing.T) {
	p := newXXDatagramPair(t, 7, 47)

	// An empty payload is valid.
	empty := datagramMustSend(t, p.initiator, "")
	if len(empty) != DatagramHeaderLen+DatagramTagLen {
		t.Fatalf("empty packet length = %d", len(empty))
	}
	if got := datagramMustReceive(t, p.responder, empty); got != "" {
		t.Fatalf("empty payload = %q", got)
	}

	maxPayload := bytes.Repeat([]byte{'x'}, DatagramMaxPayload)
	packet, err := p.initiator.Send(maxPayload)
	if err != nil {
		t.Fatalf("send maximum payload: %v", err)
	}
	if len(packet) != DatagramMaxPacketLen {
		t.Fatalf("maximum packet length = %d, want %d", len(packet), DatagramMaxPacketLen)
	}
	plain, err := p.responder.Receive(packet)
	if err != nil {
		t.Fatalf("receive maximum payload: %v", err)
	}
	if !bytes.Equal(plain, maxPayload) {
		t.Fatalf("maximum payload round trip mismatch")
	}

	seqBefore := p.initiator.SendSequence()
	tooLarge := bytes.Repeat([]byte{'y'}, DatagramMaxPayload+1)
	if _, err := p.initiator.Send(tooLarge); !errors.Is(err, ErrDatagramPayloadTooLarge) {
		t.Fatalf("oversized send error = %v, want %v", err, ErrDatagramPayloadTooLarge)
	}
	if p.initiator.SendSequence() != seqBefore {
		t.Fatalf("oversized send consumed a sequence number")
	}

	// A valid packet with one extra ciphertext byte exceeds the limit on
	// the receive side as well.
	oversized := append(datagramCopy(packet), 0x00)
	_, err = p.responder.Receive(oversized)
	datagramExpectError(t, err, ErrDatagramPayloadTooLarge, "oversized received packet")
}

func TestDatagramTransportEpochControl(t *testing.T) {
	p := newXXDatagramPair(t, 8, 48)

	// Data sent before the control must remain receivable afterwards.
	old := datagramMustSend(t, p.initiator, "old-epoch")
	if p.initiator.SendEpoch() != 0 {
		t.Fatalf("send epoch before control = %d", p.initiator.SendEpoch())
	}

	control, err := p.initiator.SendEpochControl()
	if err != nil {
		t.Fatalf("send epoch control: %v", err)
	}
	if kind := DatagramKind(control[datagramOffsetKind]); kind != DatagramKindEpochControl {
		t.Fatalf("control packet kind = %d", kind)
	}
	if epoch := binary.BigEndian.Uint32(control[datagramOffsetEpoch : datagramOffsetEpoch+4]); epoch != 0 {
		t.Fatalf("control packet was not sent under the current epoch: %d", epoch)
	}
	if p.initiator.SendEpoch() != 1 {
		t.Fatalf("sender did not advance to epoch 1: %d", p.initiator.SendEpoch())
	}
	if p.initiator.SendSequence() != 0 {
		t.Fatalf("sender sequence did not restart: %d", p.initiator.SendSequence())
	}
	if p.responder.ReceiveEpoch() != 0 {
		t.Fatalf("receiver advanced before receiving control")
	}

	if _, err := p.responder.Receive(control); err != nil {
		t.Fatalf("receive epoch control: %v", err)
	}
	if p.responder.ReceiveEpoch() != 1 {
		t.Fatalf("receiver epoch after control = %d", p.responder.ReceiveEpoch())
	}
	if epoch, ok := p.responder.PreviousReceiveEpoch(); !ok || epoch != 0 {
		t.Fatalf("receiver previous epoch = %d, ok=%v", epoch, ok)
	}

	newData := datagramMustSend(t, p.initiator, "new-epoch")
	if epoch := binary.BigEndian.Uint32(newData[datagramOffsetEpoch : datagramOffsetEpoch+4]); epoch != 1 {
		t.Fatalf("new data packet epoch = %d", epoch)
	}
	if got := datagramMustReceive(t, p.responder, newData); got != "new-epoch" {
		t.Fatalf("new epoch payload = %q", got)
	}

	// Late data from the previous epoch is still accepted.
	if got := datagramMustReceive(t, p.responder, old); got != "old-epoch" {
		t.Fatalf("late previous-epoch payload = %q", got)
	}
	_, err = p.responder.Receive(old)
	datagramExpectError(t, err, ErrDatagramReplay, "duplicate previous-epoch packet")
}

func TestDatagramTransportControlLossAndRetransmission(t *testing.T) {
	p := newXXDatagramPair(t, 9, 49)

	old := datagramMustSend(t, p.initiator, "old")
	control, err := p.initiator.SendEpochControl()
	if err != nil {
		t.Fatalf("send epoch control: %v", err)
	}
	newData := datagramMustSend(t, p.initiator, "new")

	// New-epoch data arriving before the control must be refused and must
	// not cause any key to be derived.
	_, err = p.responder.Receive(newData)
	datagramExpectError(t, err, ErrDatagramEpochNotAuthorized, "data before control")
	if p.responder.ReceiveEpoch() != 0 {
		t.Fatalf("receiver advanced on unauthorized data: %d", p.responder.ReceiveEpoch())
	}
	if _, ok := p.responder.PreviousReceiveEpoch(); ok {
		t.Fatalf("receiver created a previous epoch without control")
	}

	// The control was "lost"; the sender retransmits it byte for byte.
	retransmitted, err := p.initiator.RetransmitEpochControl()
	if err != nil {
		t.Fatalf("retransmit epoch control: %v", err)
	}
	if !bytes.Equal(retransmitted, control) {
		t.Fatalf("retransmitted control differs from original")
	}
	if _, err := p.responder.Receive(retransmitted); err != nil {
		t.Fatalf("receive retransmitted control: %v", err)
	}

	// The previously refused new-epoch packet is now acceptable.
	if got := datagramMustReceive(t, p.responder, newData); got != "new" {
		t.Fatalf("new data after retransmitted control = %q", got)
	}
	if got := datagramMustReceive(t, p.responder, old); got != "old" {
		t.Fatalf("old data after control = %q", got)
	}

	// Retransmitting after the control was already applied is rejected and
	// leaves the receiver unchanged.
	_, err = p.responder.Receive(retransmitted)
	if err == nil {
		t.Fatalf("applied control was accepted again")
	}
	if p.responder.ReceiveEpoch() != 1 {
		t.Fatalf("duplicate control changed receive epoch: %d", p.responder.ReceiveEpoch())
	}
}

func TestDatagramTransportSkippedAndUnauthorizedEpochs(t *testing.T) {
	p := newXXDatagramPair(t, 10, 50)

	first, err := p.initiator.SendEpochControl() // epoch 0 -> 1
	if err != nil {
		t.Fatalf("first control: %v", err)
	}
	second, err := p.initiator.SendEpochControl() // epoch 1 -> 2
	if err != nil {
		t.Fatalf("second control: %v", err)
	}
	if p.initiator.SendEpoch() != 2 {
		t.Fatalf("sender epoch = %d", p.initiator.SendEpoch())
	}

	// Delivering the second control first would skip generation 1. It must
	// not be accepted and must not cause generation-1 keys to be derived.
	_, err = p.responder.Receive(second)
	datagramExpectError(t, err, ErrDatagramEpochNotAuthorized, "skipped generation control")
	if p.responder.ReceiveEpoch() != 0 {
		t.Fatalf("skipped control advanced receiver to %d", p.responder.ReceiveEpoch())
	}

	// An arbitrary packet claiming an unauthorized future epoch is
	// refused before any trial derivation.
	epochOne := datagramMustSend(t, p.initiator, "epoch-2-data")
	future := datagramCopy(epochOne)
	binary.BigEndian.PutUint32(future[datagramOffsetEpoch:datagramOffsetEpoch+4], 3)
	_, err = p.responder.Receive(future)
	datagramExpectError(t, err, ErrDatagramEpochNotAuthorized, "unauthorized future epoch")

	// In-order controls work and authorize exactly one generation each.
	if _, err := p.responder.Receive(first); err != nil {
		t.Fatalf("first control in order: %v", err)
	}
	if p.responder.ReceiveEpoch() != 1 {
		t.Fatalf("receiver epoch after first control = %d", p.responder.ReceiveEpoch())
	}
	if _, err := p.responder.Receive(second); err != nil {
		t.Fatalf("second control in order: %v", err)
	}
	if p.responder.ReceiveEpoch() != 2 {
		t.Fatalf("receiver epoch after second control = %d", p.responder.ReceiveEpoch())
	}
	if got := datagramMustReceive(t, p.responder, epochOne); got != "epoch-2-data" {
		t.Fatalf("epoch-2 data = %q", got)
	}
}

func TestDatagramTransportStaleControlKeepsReplayWindows(t *testing.T) {
	p := newXXDatagramPair(t, 11, 51)

	// Sequence numbers under epoch 0.
	p0 := datagramMustSend(t, p.initiator, "p0") // 0
	p1 := datagramMustSend(t, p.initiator, "p1") // 1
	p2 := datagramMustSend(t, p.initiator, "p2") // 2
	p3 := datagramMustSend(t, p.initiator, "p3") // 3

	datagramMustReceive(t, p.responder, p0)
	datagramMustReceive(t, p.responder, p2)

	control, err := p.initiator.SendEpochControl() // epoch 0, sequence 4
	if err != nil {
		t.Fatalf("send control: %v", err)
	}
	if _, err := p.responder.Receive(control); err != nil {
		t.Fatalf("apply control: %v", err)
	}

	// Replaying the control under the now-previous epoch must be rejected
	// without resetting either window.
	_, err = p.responder.Receive(control)
	if err == nil {
		t.Fatalf("stale control was accepted")
	}
	if p.responder.ReceiveEpoch() != 1 {
		t.Fatalf("stale control changed the current epoch: %d", p.responder.ReceiveEpoch())
	}

	// The previous epoch's window was carried over intact: unseen holes
	// are accepted, already-seen packets are still duplicates.
	if got := datagramMustReceive(t, p.responder, p1); got != "p1" {
		t.Fatalf("unseen previous-epoch hole = %q", got)
	}
	if got := datagramMustReceive(t, p.responder, p3); got != "p3" {
		t.Fatalf("unseen previous-epoch tail = %q", got)
	}
	for _, packet := range [][]byte{p0, p2} {
		_, err = p.responder.Receive(packet)
		datagramExpectError(t, err, ErrDatagramReplay, "previous-epoch duplicate")
	}

	// After a second generation, epoch 0 is gone entirely.
	if _, err := p.initiator.SendEpochControl(); err != nil {
		t.Fatalf("second control: %v", err)
	}
	secondControl, err := p.initiator.RetransmitEpochControl()
	if err != nil {
		t.Fatalf("retransmit second control: %v", err)
	}
	if _, err := p.responder.Receive(secondControl); err != nil {
		t.Fatalf("apply second control: %v", err)
	}
	epochZeroLate := datagramMustSend(t, p.initiator, "stale") // epoch 2 now
	binary.BigEndian.PutUint32(epochZeroLate[datagramOffsetEpoch:datagramOffsetEpoch+4], 0)
	_, err = p.responder.Receive(epochZeroLate)
	datagramExpectError(t, err, ErrDatagramEpochUnavailable, "epoch-0 packet after two generations")
}

func TestDatagramTransportAuthenticatedHeaderBinding(t *testing.T) {
	p := newXXDatagramPair(t, 17, 57)

	packets := make([][]byte, 5)
	for i := range packets {
		packets[i] = datagramMustSend(t, p.initiator, "payload")
	}

	// Tampering with the epoch claims an unauthorized generation and is
	// refused before any key is derived, without touching receive state.
	tamperedEpoch := datagramCopy(packets[0])
	binary.BigEndian.PutUint32(tamperedEpoch[datagramOffsetEpoch:datagramOffsetEpoch+4], 1)
	_, err := p.responder.Receive(tamperedEpoch)
	datagramExpectError(t, err, ErrDatagramEpochNotAuthorized, "tampered epoch header")

	// Direction is also authenticated. Flipping the byte to the other
	// valid direction is a semantic rejection and cannot be decrypted.
	tamperedDir := datagramCopy(packets[0])
	tamperedDir[datagramOffsetDirection] = byte(DirectionResponderToInitiator)
	_, err = p.responder.Receive(tamperedDir)
	datagramExpectError(t, err, ErrDatagramDirection, "tampered direction header")

	// Once generation 1 is authorized, an epoch-1 data packet relabelled
	// as epoch 0 (still retained as the previous epoch) reaches the AEAD
	// with the wrong key and fails authentication, proving the epoch is
	// covered by the tag rather than matched only syntactically.
	oldPacket := datagramMustSend(t, p.initiator, "old-epoch-data")
	control, err := p.initiator.SendEpochControl()
	if err != nil {
		t.Fatalf("send control: %v", err)
	}
	if _, err := p.responder.Receive(control); err != nil {
		t.Fatalf("receive control: %v", err)
	}
	newPacket := datagramMustSend(t, p.initiator, "epoch-one")
	relabelled := datagramCopy(newPacket)
	binary.BigEndian.PutUint32(relabelled[datagramOffsetEpoch:datagramOffsetEpoch+4], 0)
	_, err = p.responder.Receive(relabelled)
	datagramExpectError(t, err, ErrDatagramAuthentication, "epoch relabelled into a retained generation")

	// The untouched packets are still accepted in any order.
	if got := datagramMustReceive(t, p.responder, packets[0]); got != "payload" {
		t.Fatalf("packet 0 after header tampering = %q", got)
	}
	if got := datagramMustReceive(t, p.responder, packets[3]); got != "payload" {
		t.Fatalf("packet 3 after header tampering = %q", got)
	}
	if got := datagramMustReceive(t, p.responder, oldPacket); got != "old-epoch-data" {
		t.Fatalf("previous-epoch packet after relabelling test = %q", got)
	}
	if got := datagramMustReceive(t, p.responder, newPacket); got != "epoch-one" {
		t.Fatalf("current-epoch packet after relabelling test = %q", got)
	}
}

func TestDatagramTransportInvalidControlPayloads(t *testing.T) {
	p := newXXDatagramPair(t, 18, 58)

	// A control packet whose authenticated plaintext skips a generation:
	// target 2 while the receiver is at epoch 0. It authenticates but must
	// be rejected, derive nothing, and not mark sequence 0 as seen.
	skip := p.initiator.seal(DatagramKindEpochControl, 0, 0, datagramControlFor(2))
	_, err := p.responder.Receive(skip)
	datagramExpectError(t, err, ErrDatagramControlInvalid, "control skipping a generation")
	if p.responder.ReceiveEpoch() != 0 {
		t.Fatalf("invalid control advanced epoch: %d", p.responder.ReceiveEpoch())
	}
	if _, ok := p.responder.PreviousReceiveEpoch(); ok {
		t.Fatalf("invalid control created a previous epoch")
	}

	// Sequence 0 was not recorded, so a legitimate data packet at
	// sequence 0 is still deliverable.
	data := datagramMustSend(t, p.initiator, "seq-zero")
	if got := datagramMustReceive(t, p.responder, data); got != "seq-zero" {
		t.Fatalf("data at sequence 0 after invalid control = %q", got)
	}

	// Control payloads with a bad magic, a stale target, or the wrong
	// length are rejected.
	for name, payload := range map[string][]byte{
		"bad magic":    append([]byte{0xde, 0xad, 0xbe, 0xef}, 0x00, 0x00, 0x00, 0x01),
		"stale target": datagramControlFor(0),
		"short":        {0x4e, 0x44, 0x43, 0x31},
		"long":         append(datagramControlFor(1), 0xff),
	} {
		bad := p.initiator.seal(DatagramKindEpochControl, 0, 1, payload)
		_, err := p.responder.Receive(bad)
		datagramExpectError(t, err, ErrDatagramControlInvalid, "control with "+name)
	}
	if p.responder.ReceiveEpoch() != 0 {
		t.Fatalf("invalid control payloads advanced epoch: %d", p.responder.ReceiveEpoch())
	}

	// A genuine control still works afterwards.
	control, err := p.initiator.SendEpochControl()
	if err != nil {
		t.Fatalf("send control: %v", err)
	}
	if _, err := p.responder.Receive(control); err != nil {
		t.Fatalf("receive genuine control: %v", err)
	}
	if p.responder.ReceiveEpoch() != 1 {
		t.Fatalf("genuine control epoch = %d", p.responder.ReceiveEpoch())
	}
}

func TestDatagramTransportCrossHandshakeReplay(t *testing.T) {
	a := newXXDatagramPair(t, 12, 52)
	b := newXXDatagramPair(t, 13, 53)

	packetA := datagramMustSend(t, a.initiator, "from-session-a")
	controlA, err := a.initiator.SendEpochControl()
	if err != nil {
		t.Fatalf("session A control: %v", err)
	}

	// Both data and control packets from session A are foreign to B.
	_, err = b.responder.Receive(packetA)
	datagramExpectError(t, err, ErrDatagramSession, "cross-session data")
	_, err = b.responder.Receive(controlA)
	datagramExpectError(t, err, ErrDatagramSession, "cross-session control")
	if b.responder.ReceiveEpoch() != 0 {
		t.Fatalf("foreign control changed session B epoch: %d", b.responder.ReceiveEpoch())
	}

	// Session A's own receiver is unaffected.
	if got := datagramMustReceive(t, a.responder, packetA); got != "from-session-a" {
		t.Fatalf("session A data = %q", got)
	}
	if _, err := a.responder.Receive(controlA); err != nil {
		t.Fatalf("session A control: %v", err)
	}
}

func TestDatagramTransportReverseAndMisconfiguredDirections(t *testing.T) {
	p := newXXDatagramPair(t, 14, 54)

	// The responder's packets travel the opposite direction.
	reverse := datagramMustSend(t, p.responder, "reverse")
	if got := datagramMustReceive(t, p.initiator, reverse); got != "reverse" {
		t.Fatalf("reverse payload = %q", got)
	}

	// Presenting a responder packet to the responder is a direction error.
	_, err := p.responder.Receive(reverse)
	datagramExpectError(t, err, ErrDatagramDirection, "reverse packet looped back")

	// Presenting an initiator packet to the initiator is likewise an error.
	initiatorPacket := datagramMustSend(t, p.initiator, "forward")
	_, err = p.initiator.Receive(initiatorPacket)
	datagramExpectError(t, err, ErrDatagramDirection, "forward packet looped back")

	// Both peers must not be able to use the same direction; swapping the
	// two keys into a single transport is refused outright.
	duplicate := p.initiatorI2R
	if _, err := NewDatagramTransport(true, duplicate, duplicate); !errors.Is(err, ErrDatagramDuplicateKeys) {
		t.Fatalf("duplicate direction keys error = %v", err)
	}
	if _, err := NewDatagramTransport(true, nil, p.initiatorR2I); err == nil {
		t.Fatalf("nil direction key was accepted")
	}

	// Direction is checked independently of session identity: a transport
	// with the correct session and keys but the wrong receive direction
	// rejects the packet without touching its receive state.
	wrongDir := *p.responder
	wrongDir.recvDir = DirectionResponderToInitiator
	_, err = wrongDir.Receive(initiatorPacket)
	datagramExpectError(t, err, ErrDatagramDirection, "misconfigured responder receive direction")
	if wrongDir.ReceiveEpoch() != 0 {
		t.Fatalf("direction rejection changed receive state")
	}
}

func TestDatagramTransportSequenceExhaustion(t *testing.T) {
	p := newXXDatagramPair(t, 15, 55)

	// A datagram at the maximum permitted nonce is still valid.
	p.initiator.UnsafeSetSendSequence(MaxNonce)
	last := datagramMustSend(t, p.initiator, "last-valid")
	seq := binary.BigEndian.Uint64(last[datagramOffsetSequence : datagramOffsetSequence+8])
	if seq != MaxNonce {
		t.Fatalf("last packet sequence = %d, want %d", seq, MaxNonce)
	}
	if got := datagramMustReceive(t, p.responder, last); got != "last-valid" {
		t.Fatalf("maximum nonce payload = %q", got)
	}

	// The counter may not wrap: once exhausted, sends are refused and the
	// sequence number does not move.
	before := p.initiator.SendSequence()
	if before != MaxNonce+1 {
		t.Fatalf("send sequence after maximum = %d", before)
	}
	if _, err := p.initiator.Send([]byte("overflow")); !errors.Is(err, ErrDatagramMaxNonce) {
		t.Fatalf("send past maximum error = %v", err)
	}
	if p.initiator.SendSequence() != before {
		t.Fatalf("failed send changed the sequence number")
	}

	p.initiator.UnsafeSetSendSequence(^uint64(0))
	if _, err := p.initiator.Send([]byte("overflow")); !errors.Is(err, ErrDatagramMaxNonce) {
		t.Fatalf("send with wrapped sequence error = %v", err)
	}
	if p.initiator.SendSequence() != ^uint64(0) {
		t.Fatalf("failed wrapped send changed the sequence number")
	}
}

func TestDatagramTransportDirectionsAreIndependent(t *testing.T) {
	p := newXXDatagramPair(t, 16, 56)

	// Advance only the initiator's sending epoch.
	control, err := p.initiator.SendEpochControl()
	if err != nil {
		t.Fatalf("initiator control: %v", err)
	}
	if _, err := p.responder.Receive(control); err != nil {
		t.Fatalf("responder receive initiator control: %v", err)
	}
	if p.responder.ReceiveEpoch() != 1 {
		t.Fatalf("responder receive epoch = %d", p.responder.ReceiveEpoch())
	}
	if p.responder.SendEpoch() != 0 || p.initiator.ReceiveEpoch() != 0 {
		t.Fatalf("opposite direction epoch changed")
	}

	// The reverse direction still uses epoch 0 and is unaffected.
	reverse := datagramMustSend(t, p.responder, "still-epoch-zero")
	if epoch := binary.BigEndian.Uint32(reverse[datagramOffsetEpoch : datagramOffsetEpoch+4]); epoch != 0 {
		t.Fatalf("reverse direction epoch = %d", epoch)
	}
	if got := datagramMustReceive(t, p.initiator, reverse); got != "still-epoch-zero" {
		t.Fatalf("reverse payload = %q", got)
	}
}
