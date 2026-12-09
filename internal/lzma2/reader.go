// Package lzma2 implements the LZMA2 decompressor.
package lzma2

import (
	"errors"
	"fmt"
	"io"

	"github.com/ulikunitz/xz/lzma"
)

type readCloser struct {
	c io.Closer
	r io.Reader
}

var (
	errAlreadyClosed          = errors.New("lzma2: already closed")
	errNeedOneReader          = errors.New("lzma2: need exactly one reader")
	errInsufficientProperties = errors.New("lzma2: not enough properties")
	errInvalidProperties      = errors.New("lzma2: invalid properties")
)

func (rc *readCloser) Close() error {
	if rc.c == nil || rc.r == nil {
		return errAlreadyClosed
	}

	if err := rc.c.Close(); err != nil {
		return fmt.Errorf("lzma2: error closing: %w", err)
	}

	rc.c, rc.r = nil, nil

	return nil
}

func (rc *readCloser) Read(p []byte) (int, error) {
	if rc.r == nil {
		return 0, errAlreadyClosed
	}

	n, err := rc.r.Read(p)
	if err != nil && !errors.Is(err, io.EOF) {
		err = fmt.Errorf("lzma2: error reading: %w", err)
	}

	return n, err
}

// boundedDictCap limits the dictionary allocation to the amount of output
// the coder can produce. A valid LZMA2 stream can never reference history
// beyond the bytes it has already emitted, so a dictionary declared in the
// hundreds of megabytes or gigabytes for a few kilobytes of content does
// not need to be allocated in full. The decoder requires at least
// lzma.MinDictCap bytes and rejects capacities above lzma.MaxDictCap.
func boundedDictCap(declared int, outputSize uint64) int {
	const minCap = lzma.MinDictCap
	maxCap := lzma.MaxDictCap

	if declared > maxCap {
		declared = maxCap
	}

	if outputSize > 0 && outputSize < uint64(declared) {
		switch {
		case outputSize <= uint64(minCap):
			return minCap
		case outputSize > uint64(maxCap):
			return maxCap
		default:
			// outputSize is within [minCap+1, maxCap] and fits int on
			// 64-bit platforms; on 32-bit the Verify call below rejects
			// an overflowed value and the archive is returned as an error.
			return int(outputSize) //nolint:gosec
		}
	}

	return declared
}

// NewReader returns a new LZMA2 io.ReadCloser. The uncompressedSize is the
// coder's declared output size and is used to bound the dictionary
// allocation for archives that declare a far larger dictionary than their
// actual content.
func NewReader(p []byte, uncompressedSize uint64, readers []io.ReadCloser) (io.ReadCloser, error) {
	if len(readers) != 1 {
		return nil, errNeedOneReader
	}

	if len(p) != 1 {
		return nil, errInsufficientProperties
	}

	if p[0] > 40 {
		return nil, errInvalidProperties
	}

	dictCap := (2 | (int(p[0]) & 1)) << (p[0]/2 + 11) // This gem came from Lzma2Dec.c
	dictCap = boundedDictCap(dictCap, uncompressedSize)

	config := lzma.Reader2Config{
		DictCap: dictCap,
	}

	if err := config.Verify(); err != nil {
		return nil, fmt.Errorf("lzma2: error verifying config: %w", err)
	}

	lr, err := config.NewReader2(readers[0])
	if err != nil {
		return nil, fmt.Errorf("lzma2: error creating reader: %w", err)
	}

	return &readCloser{
		c: readers[0],
		r: lr,
	}, nil
}
