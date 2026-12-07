// Copyright 2014-2022 Ulrich Kunitz. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package lzma

import (
	"errors"
	"io"

	"github.com/ulikunitz/xz/internal/xlog"
)

// Reader2Config stores the parameters for the LZMA2 reader.
// format.
type Reader2Config struct {
	DictCap int
	// MaxOutputSize caps the cumulative number of decoded bytes the
	// reader may reserve across all chunks of its LZMA2 stream. Zero
	// means the output dimension is unlimited. A positive value is
	// inclusive: a chunk is admitted when it uses the limit exactly.
	// Every legal, non-EOS chunk reserves its full declared decoded
	// length before any of its payload is consumed, so a chunk that
	// would exceed the limit is rejected as a whole and the decoded
	// prefix is kept.
	MaxOutputSize uint64
	// MaxChunks caps the number of legal, non-EOS LZMA2 chunks the
	// reader may admit. Zero means the chunk dimension is unlimited.
	// A positive value is inclusive: admitting exactly MaxChunks
	// chunks is allowed. Each non-EOS chunk reserves one slot,
	// regardless of whether it is compressed or uncompressed and
	// independent of dictionary or property resets; the EOS chunk and
	// any outer container framing are not counted.
	MaxChunks uint64
}

// fill converts the zero values of the configuration to the default values.
func (c *Reader2Config) fill() {
	if c.DictCap == 0 {
		c.DictCap = 8 * 1024 * 1024
	}
}

// Verify checks the reader configuration for errors. Zero configuration values
// will be replaced by default values.
func (c *Reader2Config) Verify() error {
	c.fill()
	if !(MinDictCap <= c.DictCap && int64(c.DictCap) <= MaxDictCap) {
		return errors.New("lzma: dictionary capacity is out of range")
	}
	return nil
}

// Reader2 supports the reading of LZMA2 chunk sequences. Note that the
// first chunk should have a dictionary reset and the first compressed
// chunk a properties reset. The chunk sequence may not be terminated by
// an end-of-stream chunk.
//
// Each reader owns an independent resource ledger unless it was created
// through NewReader2WithBudget to share a container-level ledger. The
// ledger admits chunks on the streaming read path before their payload
// is decoded; there is no need to wrap the input in an io.LimitReader
// or to decompress the whole attachment first.
type Reader2 struct {
	r   io.Reader
	err error

	dict        *decoderDict
	ur          *uncompressedReader
	decoder     *decoder
	chunkReader io.Reader

	cstate chunkState
	budget *ChunkBudget
}

// NewReader2 creates a reader for an LZMA2 chunk sequence.
func NewReader2(lzma2 io.Reader) (r *Reader2, err error) {
	return Reader2Config{}.NewReader2(lzma2)
}

// NewReader2 creates an LZMA2 reader using the given configuration. The
// reader gets a private resource ledger initialized from
// MaxOutputSize and MaxChunks; readers created from the same
// configuration value keep independent ledgers and do not influence
// each other.
//
// The first chunk header is parsed eagerly to preserve the historical
// read staging. If that first legal chunk cannot be admitted, the
// constructor still succeeds and the first Read call returns the
// *BudgetError without having consumed the chunk payload.
func (c Reader2Config) NewReader2(lzma2 io.Reader) (r *Reader2, err error) {
	return c.newReader2(lzma2, &ChunkBudget{
		MaxOutputSize: c.MaxOutputSize,
		MaxChunks:     c.MaxChunks,
	})
}

// NewReader2WithBudget creates an LZMA2 reader that reserves its chunks
// against budget instead of a private ledger. Container formats use it
// to share one ledger across all blocks and concatenated streams. The
// configuration's own MaxOutputSize and MaxChunks fields are ignored in
// that case. As with NewReader2, a rejected first chunk is reported by
// the first Read, not by the constructor.
func (c Reader2Config) NewReader2WithBudget(lzma2 io.Reader, budget *ChunkBudget) (r *Reader2, err error) {
	if budget == nil {
		budget = &ChunkBudget{
			MaxOutputSize: c.MaxOutputSize,
			MaxChunks:     c.MaxChunks,
		}
	}
	return c.newReader2(lzma2, budget)
}

// newReader2 builds the reader and eagerly stages the first chunk. The
// ledger is always non-nil.
func (c Reader2Config) newReader2(lzma2 io.Reader, budget *ChunkBudget) (r *Reader2, err error) {
	if err = c.Verify(); err != nil {
		return nil, err
	}
	r = &Reader2{r: lzma2, cstate: start, budget: budget}
	r.dict, err = newDecoderDict(c.DictCap)
	if err != nil {
		return nil, err
	}
	if err = r.startChunk(); err != nil {
		r.err = err
	}
	return r, nil
}

// uncompressed tests whether the chunk type specifies an uncompressed
// chunk.
func uncompressed(ctype chunkType) bool {
	return ctype == cU || ctype == cUD
}

// startChunk parses a new chunk.
func (r *Reader2) startChunk() error {
	r.chunkReader = nil
	header, err := readChunkHeader(r.r)
	if err != nil {
		if err == io.EOF {
			err = io.ErrUnexpectedEOF
		}
		return err
	}
	xlog.Debugf("chunk header %v", header)
	if err = r.cstate.next(header.ctype); err != nil {
		return err
	}
	if r.cstate == stop {
		// The EOS chunk and the stream end neither consume budget
		// nor refresh any allowance.
		return io.EOF
	}
	// The header and the chunk-state transition are legal now. Admit
	// the whole chunk against both budget dimensions before touching
	// its payload, creating a payload-consuming decoder or emitting
	// any of its bytes. A failed reservation leaves the ledger
	// untouched and the underlying input positioned after the header.
	declared := uint64(header.uncompressed) + 1
	if err = r.budget.reserve(declared); err != nil {
		return err
	}
	if header.ctype == cUD || header.ctype == cLRND {
		r.dict.Reset()
	}
	size := int64(header.uncompressed) + 1
	if uncompressed(header.ctype) {
		if r.ur != nil {
			r.ur.Reopen(r.r, size)
		} else {
			r.ur = newUncompressedReader(r.r, r.dict, size)
		}
		r.chunkReader = r.ur
		return nil
	}
	br := ByteReader(io.LimitReader(r.r, int64(header.compressed)+1))
	if r.decoder == nil {
		state := newState(header.props)
		r.decoder, err = newDecoder(br, state, r.dict, size)
		if err != nil {
			return err
		}
		r.chunkReader = r.decoder
		return nil
	}
	switch header.ctype {
	case cLR:
		r.decoder.State.Reset()
	case cLRN, cLRND:
		r.decoder.State = newState(header.props)
	}
	err = r.decoder.Reopen(br, size)
	if err != nil {
		return err
	}
	r.chunkReader = r.decoder
	return nil
}

// Read reads data from the LZMA2 chunk sequence.
func (r *Reader2) Read(p []byte) (n int, err error) {
	if r.err != nil {
		return 0, r.err
	}
	for n < len(p) {
		var k int
		k, err = r.chunkReader.Read(p[n:])
		n += k
		if err != nil {
			if err == io.EOF {
				err = r.startChunk()
				if err == nil {
					continue
				}
			}
			r.err = err
			return n, err
		}
		if k == 0 {
			r.err = errors.New("lzma: Reader2 doesn't get data")
			return n, r.err
		}
	}
	return n, nil
}

// EOS returns whether the LZMA2 stream has been terminated by an
// end-of-stream chunk.
func (r *Reader2) EOS() bool {
	return r.cstate == stop
}

// uncompressedReader is used to read uncompressed chunks.
type uncompressedReader struct {
	lr   io.LimitedReader
	Dict *decoderDict
	eof  bool
	err  error
}

// newUncompressedReader initializes a new uncompressedReader.
func newUncompressedReader(r io.Reader, dict *decoderDict, size int64) *uncompressedReader {
	ur := &uncompressedReader{
		lr:   io.LimitedReader{R: r, N: size},
		Dict: dict,
	}
	return ur
}

// Reopen reinitializes an uncompressed reader.
func (ur *uncompressedReader) Reopen(r io.Reader, size int64) {
	ur.err = nil
	ur.eof = false
	ur.lr = io.LimitedReader{R: r, N: size}
}

// fill reads uncompressed data into the dictionary.
func (ur *uncompressedReader) fill() error {
	if !ur.eof {
		n, err := io.CopyN(ur.Dict, &ur.lr, int64(ur.Dict.Available()))
		if err != io.EOF {
			return err
		}
		ur.eof = true
		if n > 0 {
			return nil
		}
	}
	if ur.lr.N != 0 {
		return io.ErrUnexpectedEOF
	}
	return io.EOF
}

// Read reads uncompressed data from the limited reader.
func (ur *uncompressedReader) Read(p []byte) (n int, err error) {
	if ur.err != nil {
		return 0, ur.err
	}
	for {
		var k int
		k, err = ur.Dict.Read(p[n:])
		n += k
		if n >= len(p) {
			return n, nil
		}
		if err != nil {
			break
		}
		err = ur.fill()
		if err != nil {
			break
		}
	}
	ur.err = err
	return n, err
}
