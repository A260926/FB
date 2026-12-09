package json

import "io"

// A byteReader implements a sliding window over an io.Reader.
type byteReader struct {
	// data holds the buffered bytes. data[:start] has been consumed by
	// the scanner and may be reclaimed on the next call to extend;
	// data[start:] is the current window.
	data  []byte
	start int
	r     io.Reader
	err   error
}

// release discards n bytes from the front of the window.
func (b *byteReader) release(n int) {
	b.start += n
}

// window returns the current window.
// The window is invalidated by calls to release or extend.
func (b *byteReader) window() []byte {
	return b.data[b.start:]
}

// minReadSize is the minimum capacity allocated when the supplied buffer
// is too small to read into.
const minReadSize = 1024

// extend appends data from the underlying reader to the window and returns
// the number of bytes read. A return of zero means the reader is exhausted,
// in which case b.err records the reason (io.EOF at a clean end of stream).
//
// Per the io.Reader contract a Read may return (0, nil); that is not an
// end-of-stream signal, so such a read is retried. Consumed space at the
// front of the buffer is reclaimed in place so that steady-state operation
// allocates nothing; the buffer only grows when a single token exceeds its
// current capacity.
func (b *byteReader) extend() int {
	if b.err != nil {
		return 0
	}

	// Reclaim consumed bytes by sliding the active data to the front.
	// This reuses the existing backing array; no allocation happens here.
	if b.start > 0 {
		remaining := copy(b.data, b.data[b.start:])
		b.data = b.data[:remaining]
		b.start = 0
	}

	for {
		// The whole buffer is occupied by unconsumed bytes (a token
		// larger than the current capacity): grow before reading.
		if len(b.data) == cap(b.data) {
			b.grow()
		}
		n, err := b.r.Read(b.data[len(b.data):cap(b.data)])
		b.data = b.data[:len(b.data)+n]
		if err != nil {
			b.err = err
			return n
		}
		if n > 0 {
			return n
		}
		// The reader returned no bytes and no error; retry the read.
	}
}

// grow doubles the buffer's capacity, preserving the active window.
func (b *byteReader) grow() {
	size := cap(b.data) * 2
	if size < minReadSize {
		size = minReadSize
	}
	buf := make([]byte, len(b.data), size)
	copy(buf, b.data)
	b.data = buf
}
