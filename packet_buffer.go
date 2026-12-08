package astits

import (
	"bufio"
	"errors"
	"fmt"
	"io"

	"github.com/asticode/go-astikit"
)

// packetBuffer represents a packet buffer
type packetBuffer struct {
	packetSize int
	s          PacketSkipper
	r          io.Reader

	// packetReadBuffer is the reusable buffer handed to the packet parser.
	// It is filled with exactly packetSize bytes for every packet.
	packetReadBuffer []byte

	// ahead holds bytes already read from r while detecting the packet size
	// that belong to the next packet (the detector peeks l=193 bytes while a
	// packet is packetSize bytes long). Keeping them instead of skipping them
	// is what makes streaming readers such as sockets, os.Pipe and readers
	// that only return a few bytes per Read behave exactly like a file: the
	// first packets of the stream (PAT, PMT, ...) are never lost.
	ahead []byte
}

// newPacketBuffer creates a new packet buffer
func newPacketBuffer(r io.Reader, packetSize int, s PacketSkipper) (pb *packetBuffer, err error) {
	// Init
	pb = &packetBuffer{
		packetSize: packetSize,
		s:          s,
		r:          r,
	}

	// Packet size is not set
	if pb.packetSize == 0 {
		// Auto detect packet size. The bytes inspected by the detector are
		// retained in pb.ahead and reused as the beginning of the first
		// packets, so nothing is consumed-and-discarded.
		if pb.packetSize, pb.ahead, err = pb.detectPacketSize(); err != nil {
			err = fmt.Errorf("astits: auto detecting packet size failed: %w", err)
			return
		}
	}

	// Reusable parse buffer
	pb.packetReadBuffer = make([]byte, pb.packetSize)
	return
}

// detectPacketSize updates the packet size based on the first bytes
// Minimum packet size is 188 and is bounded by 2 sync bytes
// Assumption is made that the first byte of the reader is a sync byte.
// It returns the detected packet size together with all the bytes that were
// read (up to l), which the caller keeps as read-ahead for the first packets.
func (pb *packetBuffer) detectPacketSize() (packetSize int, b []byte, err error) {
	// Read first bytes, stitching together arbitrary short reads.
	const l = 193
	b = make([]byte, 0, l)
	for len(b) < l {
		var n int
		n, err = pb.r.Read(b[len(b):cap(b)])
		b = b[:len(b)+n]
		if err != nil {
			// A terminal error (typically io.EOF on a short capture) is fine
			// as long as we gathered enough bytes to scan; anything else
			// (or an empty stream) is reported below.
			if errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF) {
				err = nil
				break
			}
			err = fmt.Errorf("astits: reading first %d bytes failed: %w", l, err)
			return
		}
	}

	// Packet must start with a sync byte
	if len(b) == 0 || b[0] != syncByte {
		err = ErrPacketMustStartWithASyncByte
		return
	}

	// Look for sync bytes
	for idx, c := range b {
		if c == syncByte && idx >= MpegTsPacketSize {
			// Update packet size
			packetSize = idx
			return
		}
	}
	err = fmt.Errorf("astits: only one sync byte detected in first %d bytes", l)
	return
}

// readPacket fills pb.packetReadBuffer with exactly one packet, first using
// any bytes retained in pb.ahead and then reading the remainder from r with
// io.ReadFull so that short reads are transparently stitched.
func (pb *packetBuffer) readPacket() error {
	dst := pb.packetReadBuffer

	// Consume detector read-ahead first.
	if len(pb.ahead) > 0 {
		n := copy(dst, pb.ahead)
		pb.ahead = pb.ahead[n:]
		dst = dst[n:]
		if len(dst) == 0 {
			return nil
		}
	}

	_, err := io.ReadFull(pb.r, dst)
	return err
}

// autoDetectPacketSize updates the packet size based on the first bytes
// Minimum packet size is 188 and is bounded by 2 sync bytes
// Assumption is made that the first byte of the reader is a sync byte
//
// Deprecated: kept for the standalone helper/tests; packetBuffer performs the
// same detection losslessly through detectPacketSize.
func autoDetectPacketSize(r io.Reader) (packetSize int, err error) {
	// Read first bytes
	const l = 193
	var b = make([]byte, l)
	shouldRewind, rerr := peek(r, b)
	if rerr != nil {
		err = fmt.Errorf("astits: reading first %d bytes failed: %w", l, rerr)
		return
	}

	// Packet must start with a sync byte
	if b[0] != syncByte {
		err = ErrPacketMustStartWithASyncByte
		return
	}

	// Look for sync bytes
	for idx, b := range b {
		if b == syncByte && idx >= MpegTsPacketSize {
			// Update packet size
			packetSize = idx

			if !shouldRewind {
				return
			}

			// Rewind or sync reader
			var n int64
			if n, err = rewind(r); err != nil {
				err = fmt.Errorf("astits: rewinding failed: %w", err)
				return
			} else if n == -1 {
				var ls = packetSize - (l - packetSize)
				if _, err = r.Read(make([]byte, ls)); err != nil {
					err = fmt.Errorf("astits: reading %d bytes to sync reader failed: %w", ls, err)
					return
				}
			}
			return
		}
	}
	err = fmt.Errorf("astits: only one sync byte detected in first %d bytes", l)
	return
}

// bufio.Reader can't be rewinded, which leads to packet loss on packet size autodetection
// but it has handy Peek() method
// so what we do here is peeking bytes for bufio.Reader and falling back to rewinding/syncing for all other readers
func peek(r io.Reader, b []byte) (shouldRewind bool, err error) {
	if br, ok := r.(*bufio.Reader); ok {
		var bs []byte
		bs, err = br.Peek(len(b))
		if err != nil {
			return
		}
		copy(b, bs)
		return false, nil
	}

	_, err = r.Read(b)
	shouldRewind = true
	return
}

// rewind rewinds the reader if possible, otherwise n = -1
func rewind(r io.Reader) (n int64, err error) {
	if s, ok := r.(io.Seeker); ok {
		if n, err = s.Seek(0, 0); err != nil {
			err = fmt.Errorf("astits: seeking to 0 failed: %w", err)
			return
		}
		return
	}
	n = -1
	return
}

// next fetches the next packet from the buffer
func (pb *packetBuffer) next() (p *Packet, err error) {
	// Loop to make sure we return a packet even if first packets are skipped
	for p == nil {
		// Read exactly one packet, stitching together the arbitrarily short
		// reads of the underlying reader.
		if err = pb.readPacket(); err != nil {
			if errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF) {
				// A clean end of stream or a trailing partial packet are both
				// reported as no more packets, matching io.ReadFull.
				err = ErrNoMorePackets
			} else {
				err = fmt.Errorf("astits: reading %d bytes failed: %w", pb.packetSize, err)
			}
			return
		}

		// Parse packet from the reusable buffer
		if p, err = parsePacket(astikit.NewBytesIterator(pb.packetReadBuffer), pb.s); err != nil {
			if !errors.Is(err, errSkippedPacket) {
				err = fmt.Errorf("astits: building packet failed: %w", err)
				return
			}
			p = nil
		}
	}

	return
}
