package pgproto3

import (
	"io"

	"github.com/jackc/pgx/v5/internal/iobufpool"
)

// chunkReadTail is the minimum contiguous free tail a read is issued into.
// Growth is triggered when less than this remains, so a geometric step happens
// only once the current buffer is nearly full and capacity stays within ~2x of
// the bytes actually received -- including for connections parked mid-message.
const chunkReadTail = 1024

// chunkReader is a io.Reader wrapper that minimizes IO reads and memory allocations. It allocates memory in chunks and
// will read as much as will fit in the current buffer in a single call regardless of how large a read is actually
// requested. The memory returned via Next is only valid until the next call to Next.
//
// This is roughly equivalent to a bufio.Reader that only uses Peek and Discard to never copy bytes.
//
// Resumability: Next(n) is called with the same n by the decoder state machine after a read error (for example a short
// read deadline on a gateway connection). Every byte already read is retained in the buffer with its stream position
// intact, so the next call continues exactly where the failed one stopped. The buffer only grows (geometrically,
// toward n) and is compacted in place on error; it is never shrunk and regrown across deadline retries, which would
// turn a slow upload into quadratic allocation/copy churn.
type chunkReader struct {
	r io.Reader

	buf    *[]byte
	rp, wp int // buf read position and write position; bytes [rp, wp) are unconsumed

	minBufSize int
}

// newChunkReader creates and returns a new chunkReader for r with default configuration. If minBufSize is <= 0 it uses
// a default value.
func newChunkReader(r io.Reader, minBufSize int) *chunkReader {
	if minBufSize <= 0 {
		// By historical reasons Postgres currently has 8KB send buffer inside,
		// so here we want to have at least the same size buffer.
		// @see https://github.com/postgres/postgres/blob/249d64999615802752940e017ee5166e726bc7cd/src/backend/libpq/pqcomm.c#L134
		// @see https://www.postgresql.org/message-id/0cdc5485-cb3c-5e16-4a46-e3b2f7a41362%40ya.ru
		//
		// In addition, testing has found no benefit of any larger buffer.
		minBufSize = 8192
	}

	return &chunkReader{
		r:          r,
		minBufSize: minBufSize,
		buf:        iobufpool.Get(minBufSize),
	}
}

// Next returns buf filled with the next n bytes. buf is only valid until next call of Next. If an error occurs, buf
// will be nil and the reader retains every byte received so far; a later Next(n) call resumes reading the same stream.
func (r *chunkReader) Next(n int) (buf []byte, err error) {
	if n < 0 {
		return nil, io.ErrShortBuffer
	}

	// Reset the buffer if it is empty (every buffered byte has been consumed).
	if r.rp == r.wp {
		if len(*r.buf) != r.minBufSize {
			iobufpool.Put(r.buf)
			r.buf = iobufpool.Get(r.minBufSize)
		}
		r.rp = 0
		r.wp = 0
	}

	// n bytes already in buf.
	if (r.wp - r.rp) >= n {
		buf = (*r.buf)[r.rp : r.rp+n : r.rp+n]
		r.rp += n
		return buf, nil
	}

	// Keep reading until n bytes are available. The index state is only advanced
	// past the requested n on success, so an error leaves the reader exactly
	// resumable.
	for (r.wp - r.rp) < n {
		r.makeReadRoom(n)

		readBytesCount, readErr := r.r.Read((*r.buf)[r.wp:])
		r.wp += readBytesCount

		if readErr != nil {
			// A read can deliver data together with an error (a deadline that
			// fires while the final segment arrives, for instance). Match
			// io.ReadAtLeast: once the request is satisfied the error is moot.
			if (r.wp - r.rp) >= n {
				break
			}
			r.release()
			return nil, readErr
		}
	}

	buf = (*r.buf)[r.rp : r.rp+n : r.rp+n]
	r.rp += n
	return buf, nil
}

// compact moves the unconsumed bytes [rp, wp) to the start of the buffer and
// resets the indices. It is a no-op when rp is already zero.
func (r *chunkReader) compact() {
	if r.rp == 0 {
		return
	}
	unread := r.wp - r.rp
	copy((*r.buf)[:unread], (*r.buf)[r.rp:r.wp])
	r.rp = 0
	r.wp = unread
}

// makeReadRoom compacts consumed bytes and ensures a contiguous writable tail
// of at least chunkReadTail bytes after wp, growing the buffer geometrically
// when that is not enough.
//
// Growth is geometric but the final step is sized to exactly the n bytes the
// current Next call needs: allocating a fresh buffer for every doubling means
// the cumulative allocation over a message is the sum of the geometric chain
// (~2x the final size), and sizing the last step to n avoids paying for a whole
// extra power-of-two bucket when a message sits just above a boundary. The
// buffer is never grown to the full declared message length up front, so a
// connection that parks after receiving only a prefix keeps a buffer roughly
// proportional to the bytes actually received.
func (r *chunkReader) makeReadRoom(n int) {
	r.compact()

	// The buffer already covers the n bytes this Next call needs.
	if len(*r.buf) >= n {
		return
	}

	// Keep a useful read window before growing.
	if len(*r.buf)-r.wp >= chunkReadTail {
		return
	}

	// Grow geometrically toward the n bytes requested by this Next call. The
	// step that first reaches n is sized exactly to n: the sum of the chain is
	// then ~2n instead of ~4n (which a power-of-two rounding plus a duplicated
	// final step would produce).
	newLen := len(*r.buf) * 2
	if newLen >= n || newLen*2 >= n {
		newLen = n
	}
	if newLen <= len(*r.buf) {
		newLen = len(*r.buf) + 1
	}

	// Exact-size allocation keeps the geometric chain's cumulative cost at
	// ~2*n and avoids pool bucket rounding on the final step. Power-of-two
	// buffers are returned to the pool below.
	bigBuf := make([]byte, newLen)
	copy(bigBuf[:r.wp], (*r.buf)[:r.wp])
	iobufpool.Put(r.buf)
	r.buf = &bigBuf
}

// release is called when a Next cannot complete because the underlying reader
// returned an error (typically a read deadline on a slow or idle connection).
// It compacts the unconsumed bytes to the front so the next Next call resumes
// at the same stream position with a contiguous buffer. The backing array is
// kept (it is geometrically sized to track received bytes, at most ~2x the
// held prefix), so repeated deadline retries neither reallocate the
// accumulation chain nor pin a buffer sized to the declared message length.
func (r *chunkReader) release() {
	r.compact()
}
