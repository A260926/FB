package json

import "io"

// A byteReader implements a sliding window over an io.Reader.
type byteReader struct {
	data   []byte
	offset int
	r      io.Reader
	err    error
}

// release discards n bytes from the front of the window.
func (b *byteReader) release(n int) {
	b.offset += n
}

// window returns the current window.
// The window is invalidated by calls to release or extend.
func (b *byteReader) window() []byte {
	return b.data[b.offset:]
}

// newBufferSize is the minimum capacity allocated when the window needs
// to grow.
const newBufferSize = 4096

// extend extends the window with data from the underlying reader.
//
// A Read that returns (0, nil) is retried immediately: per the io.Reader
// contract it means no data was available, not end of stream. Data already
// in the window is moved in place rather than copied into a freshly
// allocated buffer; a new buffer is only allocated when the active data
// no longer fits.
func (b *byteReader) extend() int {
	if b.err != nil {
		return 0
	}

	// Reclaim the consumed front of the buffer once at least half the
	// capacity is wasted. This keeps the amortized move cost linear.
	if b.offset > 0 && b.offset*2 >= cap(b.data) {
		b.compact()
	}
	// The window is full of active data; grow before reading.
	if len(b.data) == cap(b.data) {
		b.grow()
	}

	for {
		n, err := b.r.Read(b.data[len(b.data):cap(b.data)])
		b.data = b.data[:len(b.data)+n]
		b.err = err
		if n > 0 || err != nil {
			return n
		}
		// Empty read with no error: nothing happened, try again.
	}
}

// compact moves the active data to the front of the existing buffer.
func (b *byteReader) compact() {
	active := copy(b.data, b.data[b.offset:])
	b.data = b.data[:active]
	b.offset = 0
}

// grow grows the buffer, moving the active data to the front.
func (b *byteReader) grow() {
	active := len(b.data) - b.offset
	buf := make([]byte, max(cap(b.data)*2, active*2, newBufferSize))
	copy(buf, b.data[b.offset:])
	b.data = buf[:active]
	b.offset = 0
}
