package sevenzip

import (
	"errors"
	"fmt"

	"github.com/bodgit/sevenzip/internal/util"
)

// errCountExceedsData is returned when a header declares more repeated
// entries than the bytes available to encode them. Such declarations are
// characteristic of malformed or malicious archives that try to force
// large slice allocations before the parser reaches the truncated data.
var errCountExceedsData = errors.New("sevenzip: declared count exceeds available header data")

// maxHeaderEntries is a generous ceiling on the number of repeated entries
// a single header structure may declare. Real-world archives in this
// library's supported range have at most tens of thousands of files; the
// byte-budget checks are the primary defence against inflated counts, this
// bound only prevents a pathological declaration from reaching an
// oversized allocation or a runtime panic.
const maxHeaderEntries = 1 << 20 // 1,048,576

// remainingReader is implemented by header readers that can report how many
// bytes of the header stream have not yet been consumed by the parser.
type remainingReader interface {
	Remaining() uint64
}

// countingReader wraps a util.Reader and counts the bytes handed to the
// parser. The count is logical consumption (bytes returned by Read/ReadByte),
// not bytes pulled from the underlying reader by buffering, so it stays
// accurate for small headers that fit inside a bufio.Reader buffer.
type countingReader struct {
	r     util.Reader
	read  uint64
	total uint64
}

func newCountingReader(r util.Reader, total uint64) *countingReader {
	return &countingReader{r: r, total: total}
}

func (c *countingReader) Read(p []byte) (int, error) {
	n, err := c.r.Read(p)
	c.read += uint64(n)
	return n, err //nolint:wrapcheck
}

func (c *countingReader) ReadByte() (byte, error) {
	b, err := c.r.ReadByte()
	if err == nil {
		c.read++
	}
	return b, err //nolint:wrapcheck
}

// Remaining returns the number of header bytes the parser has not consumed
// yet, capped at the total header length supplied to the reader.
func (c *countingReader) Remaining() uint64 {
	if c.read >= c.total {
		return 0
	}
	return c.total - c.read
}

// checkCountBudget rejects a count-driven structure when the declared number
// of entries cannot possibly be encoded in the bytes still available in r.
// minBytesPerEntry is a conservative lower bound on the encoded size of one
// entry. Readers without a Remaining method (for example the synthetic
// buffers used by the package's unit tests) are only subject to the
// absolute entry ceiling.
func checkCountBudget(r util.Reader, count, minBytesPerEntry uint64) error {
	if count > maxHeaderEntries {
		return fmt.Errorf("%w: count=%d exceeds maximum %d", errCountExceedsData, count, maxHeaderEntries)
	}

	rr, ok := r.(remainingReader)
	if !ok || count == 0 {
		return nil
	}

	remaining := rr.Remaining()

	if minBytesPerEntry == 0 {
		minBytesPerEntry = 1
	}

	// Compare by division to avoid overflow in count*minBytesPerEntry.
	if count > remaining/minBytesPerEntry {
		return fmt.Errorf("%w: count=%d needs at least %d byte(s) per entry but only %d header byte(s) remain",
			errCountExceedsData, count, minBytesPerEntry, remaining)
	}

	return nil
}
