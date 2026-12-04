package noise

import (
	"crypto/subtle"
	"encoding/binary"
	"errors"
)

// Datagram transport constants. A datagram packet has a fixed-size,
// authenticated header followed by an AEAD-protected payload. All header
// fields are passed to the AEAD as associated data.
const (
	// DatagramVersion is the fixed version byte at the start of every packet.
	DatagramVersion byte = 0x01

	// DatagramSessionIDLen is the number of bytes in a session identifier.
	DatagramSessionIDLen = 16

	// DatagramMaxPayload is the maximum plaintext payload accepted in a
	// single datagram.
	DatagramMaxPayload = 1200

	// DatagramTagLen is the AEAD authentication tag length used by all
	// CipherSuites in this package.
	DatagramTagLen = 16

	// DatagramReplayWindow is the number of sequence numbers tracked per
	// direction and epoch.
	DatagramReplayWindow = 128

	// DatagramHeaderLen is the fixed size of the authenticated header.
	DatagramHeaderLen = 1 + DatagramSessionIDLen + 1 + 4 + 8 + 1

	// DatagramMaxPacketLen is the maximum size of a complete packet.
	DatagramMaxPacketLen = DatagramHeaderLen + DatagramMaxPayload + DatagramTagLen
)

// Fixed header offsets.
const (
	datagramOffsetVersion   = 0
	datagramOffsetSession   = datagramOffsetVersion + 1
	datagramOffsetDirection = datagramOffsetSession + DatagramSessionIDLen
	datagramOffsetEpoch     = datagramOffsetDirection + 1
	datagramOffsetSequence  = datagramOffsetEpoch + 4
	datagramOffsetKind      = datagramOffsetSequence + 8
)

// A DatagramDirection identifies which peer sends a packet. It is part of the
// authenticated header, so each direction is cryptographically bound to its
// own key.
type DatagramDirection byte

const (
	// DirectionInitiatorToResponder is used for packets sent by the Noise
	// initiator and received by the Noise responder.
	DirectionInitiatorToResponder DatagramDirection = 0x00

	// DirectionResponderToInitiator is used for packets sent by the Noise
	// responder and received by the Noise initiator.
	DirectionResponderToInitiator DatagramDirection = 0x01
)

// A DatagramKind classifies the payload of a packet.
type DatagramKind byte

const (
	// DatagramKindData carries application data.
	DatagramKindData DatagramKind = 0x01

	// DatagramKindEpochControl authorizes exactly the next epoch for the
	// direction in which it is sent.
	DatagramKindEpochControl DatagramKind = 0x02
)

// Errors returned by DatagramTransport.
var (
	ErrDatagramTooShort           = errors.New("noise: datagram is too short")
	ErrDatagramVersion            = errors.New("noise: unsupported datagram version")
	ErrDatagramSession            = errors.New("noise: datagram belongs to a different session")
	ErrDatagramDirection          = errors.New("noise: datagram has the wrong direction")
	ErrDatagramKind               = errors.New("noise: unknown datagram kind")
	ErrDatagramPayloadTooLarge    = errors.New("noise: datagram payload exceeds 1200 bytes")
	ErrDatagramAuthentication     = errors.New("noise: datagram authentication failed")
	ErrDatagramReplay             = errors.New("noise: datagram sequence is a duplicate or outside the replay window")
	ErrDatagramEpochNotAuthorized = errors.New("noise: datagram uses an epoch that has not been authorized")
	ErrDatagramEpochUnavailable   = errors.New("noise: datagram epoch key is no longer available")
	ErrDatagramEpochExhausted     = errors.New("noise: datagram epoch counter exhausted")
	ErrDatagramControlInvalid     = errors.New("noise: invalid epoch control packet")
	ErrDatagramMaxNonce           = errors.New("noise: datagram sender has reached the maximum nonce")
	ErrDatagramDuplicateKeys      = errors.New("noise: the same key cannot be used for both directions")
	ErrDatagramCipherSuite        = errors.New("noise: datagram direction keys use different cipher suites")
	ErrNoEpochControlToRetransmit = errors.New("noise: no epoch control packet is available for retransmission")
)

var (
	datagramControlMagic = [4]byte{'N', 'D', 'C', '1'}
	datagramSessionLabel = []byte("noise-datagram-session-v1")
	datagramKeyLabel     = []byte("NDEPv001")
)

// datagramEpochKey derives the key for the next epoch of one direction. The
// derivation is bound to the direction and the numeric epoch, and is
// deterministic on both peers.
func datagramEpochKey(cs CipherSuite, base [32]byte, dir DatagramDirection, epoch uint32) [32]byte {
	var info [len("NDEPv001") + 1 + 4]byte
	copy(info[:len(datagramKeyLabel)], datagramKeyLabel)
	info[len(datagramKeyLabel)] = byte(dir)
	binary.BigEndian.PutUint32(info[len(datagramKeyLabel)+1:], epoch)

	// HKDF with the previous direction key as chaining key. Using a fixed
	// label and the epoch counter guarantees that no peer can make the
	// receiver derive keys by guessing at an unauthenticated epoch.
	out, _, _ := hkdf(cs.Hash, 1, nil, nil, nil, base[:], info[:])
	var key [32]byte
	copy(key[:], out)
	return key
}

func datagramSessionID(cs CipherSuite, i2r, r2i [32]byte) [16]byte {
	h := cs.Hash()
	h.Write(datagramSessionLabel)
	h.Write(i2r[:])
	h.Write(r2i[:])
	sum := h.Sum(nil)
	var id [16]byte
	copy(id[:], sum[:DatagramSessionIDLen])
	return id
}

// datagramWindow is a 128-bit replay window. Bit i represents the sequence
// number max-i. A message is acceptable if it is newer than max, or if it
// falls inside the window and its bit has not been set yet.
type datagramWindow struct {
	initialized bool
	max         uint64
	bits        [2]uint64
}

func (w *datagramWindow) check(seq uint64) bool {
	if !w.initialized {
		return true
	}
	if seq > w.max {
		return true
	}
	diff := w.max - seq
	if diff >= DatagramReplayWindow {
		return false
	}
	return w.bits[diff/64]&(uint64(1)<<(diff%64)) == 0
}

// record must only be called after the packet was authenticated.
func (w *datagramWindow) record(seq uint64) {
	if !w.initialized {
		w.initialized = true
		w.max = seq
		w.bits = [2]uint64{1, 0}
		return
	}
	if seq > w.max {
		delta := seq - w.max
		if delta >= DatagramReplayWindow {
			w.bits = [2]uint64{0, 0}
		} else {
			wordShift := delta / 64
			bitShift := delta % 64
			var low, high uint64
			if wordShift == 0 {
				low = w.bits[0] << bitShift
				high = w.bits[1] << bitShift
				if bitShift != 0 {
					high |= w.bits[0] >> (64 - bitShift)
				}
			} else {
				// wordShift == 1: the old low word becomes the new
				// high word and everything above it falls out.
				low = 0
				high = w.bits[0] << bitShift
			}
			w.bits = [2]uint64{low, high}
		}
		w.max = seq
		w.bits[0] |= 1
		return
	}
	diff := w.max - seq
	if diff >= DatagramReplayWindow {
		return
	}
	w.bits[diff/64] |= uint64(1) << (diff % 64)
}

// A DatagramTransport is an out-of-order-capable datagram security layer
// established from the two directional CipherStates returned by a completed
// Noise handshake.
//
// The initiator and responder roles select the send and receive directions.
// Callers provide both direction keys explicitly; the two keys must be
// distinct, so the same key can never be used in both directions.
//
// Sequence numbers are per direction and per epoch. Each side keeps 128-bit
// replay windows for its current and (after an epoch change) previous epoch.
type DatagramTransport struct {
	cs        CipherSuite
	sessionID [16]byte
	initiator bool
	sendDir   DatagramDirection
	recvDir   DatagramDirection

	sendEpoch  uint32
	sendSeq    uint64
	sendKey    [32]byte
	sendCipher Cipher

	recvEpoch  uint32
	recvKey    [32]byte
	recvCipher Cipher
	recvWindow datagramWindow

	hasPrev    bool
	prevEpoch  uint32
	prevKey    [32]byte
	prevCipher Cipher
	prevWindow datagramWindow

	lastControl    []byte
	hasLastControl bool
}

// NewDatagramTransport builds a datagram transport from the two directional
// CipherStates of a completed Noise handshake.
//
// i2r must always be the CipherState for messages from the Noise initiator to
// the Noise responder, and r2i the CipherState for messages in the opposite
// direction. This is the same order in which the two CipherStates are returned
// by HandshakeState.WriteMessage and HandshakeState.ReadMessage: the first
// returned state always protects initiator-to-responder messages.
//
// When initiator is true the transport sends in the i2r direction and receives
// in the r2i direction; the responder does the reverse. Both keys must be
// distinct, non-nil CipherStates using the same CipherSuite.
func NewDatagramTransport(initiator bool, i2r, r2i *CipherState) (*DatagramTransport, error) {
	if i2r == nil || r2i == nil {
		return nil, ErrDatagramCipherSuite
	}
	if i2r.cs == nil || r2i.cs == nil {
		return nil, ErrDatagramCipherSuite
	}
	if string(i2r.cs.Name()) != string(r2i.cs.Name()) {
		return nil, ErrDatagramCipherSuite
	}
	if subtle.ConstantTimeCompare(i2r.k[:], r2i.k[:]) == 1 {
		return nil, ErrDatagramDuplicateKeys
	}

	t := &DatagramTransport{
		cs:        i2r.cs,
		initiator: initiator,
		sessionID: datagramSessionID(i2r.cs, i2r.k, r2i.k),
		recvEpoch: 0,
		sendEpoch: 0,
	}

	if initiator {
		t.sendDir = DirectionInitiatorToResponder
		t.recvDir = DirectionResponderToInitiator
		t.sendKey = i2r.k
		t.recvKey = r2i.k
	} else {
		t.sendDir = DirectionResponderToInitiator
		t.recvDir = DirectionInitiatorToResponder
		t.sendKey = r2i.k
		t.recvKey = i2r.k
	}
	t.sendCipher = t.cs.Cipher(t.sendKey)
	t.recvCipher = t.cs.Cipher(t.recvKey)
	return t, nil
}

// SessionID returns the identifier authenticated in every packet header.
func (t *DatagramTransport) SessionID() [16]byte { return t.sessionID }

// IsInitiator reports whether this transport is on the Noise initiator side.
func (t *DatagramTransport) IsInitiator() bool { return t.initiator }

// SendDirection returns the direction in which this transport sends.
func (t *DatagramTransport) SendDirection() DatagramDirection { return t.sendDir }

// ReceiveDirection returns the direction from which this transport receives.
func (t *DatagramTransport) ReceiveDirection() DatagramDirection { return t.recvDir }

// SendEpoch returns the current sending epoch.
func (t *DatagramTransport) SendEpoch() uint32 { return t.sendEpoch }

// ReceiveEpoch returns the current receiving epoch.
func (t *DatagramTransport) ReceiveEpoch() uint32 { return t.recvEpoch }

// SendSequence returns the sequence number that the next outgoing packet in
// the current send epoch will use.
func (t *DatagramTransport) SendSequence() uint64 { return t.sendSeq }

// PreviousReceiveEpoch returns the retained previous receive epoch, if any.
func (t *DatagramTransport) PreviousReceiveEpoch() (uint32, bool) {
	return t.prevEpoch, t.hasPrev
}

func datagramHeaderFor(sessionID [16]byte, dir DatagramDirection, epoch uint32, seq uint64, kind DatagramKind) []byte {
	hdr := make([]byte, 0, DatagramHeaderLen)
	hdr = append(hdr, DatagramVersion)
	hdr = append(hdr, sessionID[:]...)
	hdr = append(hdr, byte(dir))
	var epochBuf [4]byte
	binary.BigEndian.PutUint32(epochBuf[:], epoch)
	hdr = append(hdr, epochBuf[:]...)
	var seqBuf [8]byte
	binary.BigEndian.PutUint64(seqBuf[:], seq)
	hdr = append(hdr, seqBuf[:]...)
	hdr = append(hdr, byte(kind))
	return hdr
}

func sealDatagram(c Cipher, sessionID [16]byte, dir DatagramDirection, epoch uint32, seq uint64, kind DatagramKind, payload []byte) []byte {
	header := datagramHeaderFor(sessionID, dir, epoch, seq, kind)
	// Keep a copy for associated data so appending the ciphertext cannot
	// alias the authenticated header buffer.
	ad := make([]byte, len(header))
	copy(ad, header)
	return c.Encrypt(header, seq, ad, payload)
}

type datagramHeader struct {
	sessionID [16]byte
	direction DatagramDirection
	epoch     uint32
	sequence  uint64
	kind      DatagramKind
}

func parseDatagramHeader(packet []byte) (datagramHeader, error) {
	var h datagramHeader
	if len(packet) < DatagramHeaderLen {
		return h, ErrDatagramTooShort
	}
	if packet[datagramOffsetVersion] != DatagramVersion {
		return h, ErrDatagramVersion
	}
	copy(h.sessionID[:], packet[datagramOffsetSession:datagramOffsetSession+DatagramSessionIDLen])
	h.direction = DatagramDirection(packet[datagramOffsetDirection])
	h.epoch = binary.BigEndian.Uint32(packet[datagramOffsetEpoch : datagramOffsetEpoch+4])
	h.sequence = binary.BigEndian.Uint64(packet[datagramOffsetSequence : datagramOffsetSequence+8])
	h.kind = DatagramKind(packet[datagramOffsetKind])

	if h.direction != DirectionInitiatorToResponder && h.direction != DirectionResponderToInitiator {
		return h, ErrDatagramDirection
	}
	if h.kind != DatagramKindData && h.kind != DatagramKindEpochControl {
		return h, ErrDatagramKind
	}
	body := len(packet) - DatagramHeaderLen
	if body < DatagramTagLen {
		return h, ErrDatagramTooShort
	}
	if body > DatagramMaxPayload+DatagramTagLen {
		return h, ErrDatagramPayloadTooLarge
	}
	// 2^64-1 is reserved for rekeying, so it is never a valid datagram
	// sequence number.
	if h.sequence > MaxNonce {
		return h, ErrDatagramMaxNonce
	}
	return h, nil
}

func (t *DatagramTransport) seal(kind DatagramKind, epoch uint32, seq uint64, payload []byte) []byte {
	return sealDatagram(t.sendCipher, t.sessionID, t.sendDir, epoch, seq, kind, payload)
}

// Send encrypts payload and returns one self-contained datagram packet.
// Payloads larger than DatagramMaxPayload are rejected without consuming a
// sequence number. Once the nonce limit is reached, Send fails and the
// sequence number never wraps.
func (t *DatagramTransport) Send(payload []byte) ([]byte, error) {
	if len(payload) > DatagramMaxPayload {
		return nil, ErrDatagramPayloadTooLarge
	}
	if t.sendSeq > MaxNonce {
		return nil, ErrDatagramMaxNonce
	}
	packet := t.seal(DatagramKindData, t.sendEpoch, t.sendSeq, payload)
	t.sendSeq++
	return packet, nil
}

// Receive authenticates and decrypts one datagram packet. Packets from the
// wrong session or direction, with a bad tag, from an unauthorized epoch, or
// outside the replay window are rejected without changing any receive state.
func (t *DatagramTransport) Receive(packet []byte) ([]byte, error) {
	h, err := parseDatagramHeader(packet)
	if err != nil {
		return nil, err
	}
	if subtle.ConstantTimeCompare(h.sessionID[:], t.sessionID[:]) != 1 {
		return nil, ErrDatagramSession
	}
	if h.direction != t.recvDir {
		return nil, ErrDatagramDirection
	}

	switch h.kind {
	case DatagramKindData:
		return t.receiveData(h, packet)
	case DatagramKindEpochControl:
		return t.receiveEpochControl(h, packet)
	default:
		return nil, ErrDatagramKind
	}
}

func (t *DatagramTransport) receiveSlot(epoch uint32) (Cipher, *datagramWindow, bool, error) {
	if epoch == t.recvEpoch {
		return t.recvCipher, &t.recvWindow, true, nil
	}
	if t.hasPrev && epoch == t.prevEpoch {
		return t.prevCipher, &t.prevWindow, false, nil
	}
	if epoch > t.recvEpoch {
		// Do not speculatively derive keys for an epoch that has not
		// been authorized by an authenticated control packet.
		return nil, nil, false, ErrDatagramEpochNotAuthorized
	}
	return nil, nil, false, ErrDatagramEpochUnavailable
}

func (t *DatagramTransport) receiveData(h datagramHeader, packet []byte) ([]byte, error) {
	cipher, window, _, err := t.receiveSlot(h.epoch)
	if err != nil {
		return nil, err
	}
	if !window.check(h.sequence) {
		return nil, ErrDatagramReplay
	}
	plaintext, err := cipher.Decrypt(nil, h.sequence, packet[:DatagramHeaderLen], packet[DatagramHeaderLen:])
	if err != nil {
		return nil, ErrDatagramAuthentication
	}
	// Only a successfully authenticated packet advances the window.
	window.record(h.sequence)
	return plaintext, nil
}

func (t *DatagramTransport) receiveEpochControl(h datagramHeader, packet []byte) ([]byte, error) {
	cipher, window, current, err := t.receiveSlot(h.epoch)
	if err != nil {
		return nil, err
	}
	if !window.check(h.sequence) {
		return nil, ErrDatagramReplay
	}
	plaintext, err := cipher.Decrypt(nil, h.sequence, packet[:DatagramHeaderLen], packet[DatagramHeaderLen:])
	if err != nil {
		return nil, ErrDatagramAuthentication
	}
	target, ok := parseDatagramControl(plaintext)
	if !ok {
		return nil, ErrDatagramControlInvalid
	}

	if !current {
		// A control packet can only authorize the generation after the
		// epoch under which it was encrypted. One from the retained
		// previous epoch is stale, and must not disturb either window.
		return nil, ErrDatagramControlInvalid
	}
	if t.recvEpoch == ^uint32(0) || target != t.recvEpoch+1 {
		// Includes skipped generations. Nothing is derived.
		return nil, ErrDatagramControlInvalid
	}

	// All checks passed; commit the replay window and advance exactly one
	// generation. The old epoch stays available as the previous epoch.
	window.record(h.sequence)
	oldKey := t.recvKey
	oldCipher := t.recvCipher
	oldWindow := t.recvWindow
	oldEpoch := t.recvEpoch

	t.prevKey = oldKey
	t.prevCipher = oldCipher
	t.prevEpoch = oldEpoch
	t.prevWindow = oldWindow
	t.hasPrev = true

	newKey := datagramEpochKey(t.cs, oldKey, t.recvDir, target)
	t.recvEpoch = target
	t.recvKey = newKey
	t.recvCipher = t.cs.Cipher(newKey)
	t.recvWindow = datagramWindow{}
	return nil, nil
}

func parseDatagramControl(payload []byte) (uint32, bool) {
	if len(payload) != len(datagramControlMagic)+4 {
		return 0, false
	}
	if subtle.ConstantTimeCompare(payload[:len(datagramControlMagic)], datagramControlMagic[:]) != 1 {
		return 0, false
	}
	return binary.BigEndian.Uint32(payload[len(datagramControlMagic):]), true
}

func (t *DatagramTransport) controlPayload(target uint32) []byte {
	payload := make([]byte, len(datagramControlMagic)+4)
	copy(payload, datagramControlMagic[:])
	binary.BigEndian.PutUint32(payload[len(datagramControlMagic):], target)
	return payload
}

// sendControlPacket seals a control packet for target under the current send
// key. It does not change the sending epoch; SendEpochControl does that only
// after the control packet has been built.
func (t *DatagramTransport) sendControlPacket(target uint32) ([]byte, error) {
	if t.sendSeq > MaxNonce {
		return nil, ErrDatagramMaxNonce
	}
	packet := t.seal(DatagramKindEpochControl, t.sendEpoch, t.sendSeq, t.controlPayload(target))
	t.sendSeq++
	return packet, nil
}

func (t *DatagramTransport) advanceSendEpoch(target uint32) {
	oldKey := t.sendKey
	t.sendEpoch = target
	t.sendSeq = 0
	t.sendKey = datagramEpochKey(t.cs, oldKey, t.sendDir, target)
	t.sendCipher = t.cs.Cipher(t.sendKey)
}

// SendEpochControl creates an authenticated control packet authorizing
// exactly the next send epoch, and then moves this transport's sender to that
// epoch. The returned packet should be transmitted to the peer; if it is lost
// it may be retransmitted unchanged with RetransmitEpochControl.
//
// The opposite direction is unaffected: each direction advances its epoch (and
// retains its own replay windows) independently.
func (t *DatagramTransport) SendEpochControl() ([]byte, error) {
	if t.sendEpoch == ^uint32(0) {
		return nil, ErrDatagramEpochExhausted
	}
	target := t.sendEpoch + 1
	packet, err := t.sendControlPacket(target)
	if err != nil {
		return nil, err
	}
	t.advanceSendEpoch(target)
	t.lastControl = t.lastControl[:0]
	t.lastControl = append(t.lastControl, packet...)
	t.hasLastControl = true
	return packet, nil
}

// AdvanceEpoch is an alias for SendEpochControl.
func (t *DatagramTransport) AdvanceEpoch() ([]byte, error) { return t.SendEpochControl() }

// RetransmitEpochControl returns the most recently generated control packet,
// byte for byte, so it can be resent unchanged after loss. Generating a newer
// control packet replaces this cache.
func (t *DatagramTransport) RetransmitEpochControl() ([]byte, error) {
	if !t.hasLastControl {
		return nil, ErrNoEpochControlToRetransmit
	}
	out := make([]byte, len(t.lastControl))
	copy(out, t.lastControl)
	return out, nil
}

// UnsafeSetSendSequence replaces the outgoing sequence number. It exists for
// tests and for resuming externally persisted state; callers must not move the
// sequence backwards in normal operation. The nonce limit is always enforced
// by Send.
func (t *DatagramTransport) UnsafeSetSendSequence(seq uint64) { t.sendSeq = seq }
