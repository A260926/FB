package rardecode

import (
	"errors"
	"io"
)

const (
	minWindowSize     = 0x40000
	initialWindowSize = 1 << 14 // first decode window allocation (16 KiB)
	maxQueuedFilters  = 8192
)

var (
	ErrTooManyFilters     = errors.New("rardecode: too many filters")
	ErrInvalidFilter      = errors.New("rardecode: invalid filter")
	ErrUnsupportedDecoder = errors.New("rardecode: unsupported decoder version")
	ErrUnknownDecoder     = errors.New("rardecode: unknown decoder version")
	ErrMultipleDecoders   = errors.New("rardecode: multiple decoders in a single archive not supported")
)

// filter functions take a byte slice, the current output offset and
// returns transformed data.
type filter func(b []byte, offset int64) ([]byte, error)

// filterBlock is a block of data to be processed by a filter.
type filterBlock struct {
	length int    // length of block
	offset int    // bytes to be read before start of block
	filter filter // filter function
}

// decoder is the interface for decoding compressed data
type decoder interface {
	init(f archiveFile, reset bool, size int64, ver int) // initialize decoder for current file
	fill(dr *decodeReader) error                         // fill window with decoded data
	version() int                                        // decoder version
}

type invalidDecoder int

func (d invalidDecoder) version() int                                        { return int(d) }
func (d invalidDecoder) init(f archiveFile, reset bool, size int64, ver int) {}
func (d invalidDecoder) fill(dr *decodeReader) error {
	if d == decodeUnknownVer {
		return ErrUnknownDecoder
	}
	return ErrUnsupportedDecoder
}

// decodeReader implements io.Reader for decoding compressed data in RAR archives.
type decodeReader struct {
	archiveFile
	tot    int64          // total bytes read from window
	outbuf []byte         // buffered output
	buf    []byte         // filter buffer
	fl     []*filterBlock // list of filters each with offset relative to previous in list
	dec    decoder        // decoder being used to unpack file
	err    error          // current decoder error output
	solid  bool           // archive is solid

	win    []byte // sliding window buffer
	size   int    // win length (ring capacity)
	maxWin int    // maximum allowed win length (advertised dictionary size)
	r      int    // index in win for reads (beginning)
	w      int    // index in win for writes (end)
	off    int    // offset for copyBytes overflow
	len    int    // length of copyBytes overflow
}

func (d *decodeReader) init(f archiveFile, ver int, size int, reset, arcSolid bool, unPackedSize int64) error {
	d.outbuf = nil
	d.tot = 0
	d.err = nil
	d.solid = arcSolid
	d.len = 0
	if reset {
		d.fl = nil
	}
	d.archiveFile = f

	// initialize the sliding window. It starts small and grows on demand as
	// back-reference distances and output volume require (see growWindow),
	// capped at the dictionary size advertised by the archive. Allocating the
	// advertised dictionary up front made small solid archives allocate
	// tens of megabytes for only a few tens of kilobytes of decoded data.
	if d.win == nil {
		n := initialWindowSize
		if size > 0 && size < n {
			n = size
		}
		d.win = make([]byte, n)
		d.size = n
		d.maxWin = size
	} else {
		if size > d.maxWin {
			d.maxWin = size
		}
		if reset {
			clear(d.win[:])
		}
	}
	if reset {
		d.w = 0
	}
	d.r = d.w

	// initialize decoder
	if d.dec == nil {
		switch ver {
		case decode15Ver:
			d.dec = invalidDecoder(decode15Ver)
		case decode29Ver:
			d.dec = new(decoder29)
		case decode50Ver, decode70Ver:
			d.dec = new(decoder50)
		case decode20Ver:
			d.dec = new(decoder20)
		default:
			d.dec = invalidDecoder(decodeUnknownVer)
		}
	} else if d.dec.version() != ver {
		return ErrMultipleDecoders
	}
	d.dec.init(f, reset, unPackedSize, ver)
	return nil
}

// notFull returns if the window is not full
func (d *decodeReader) notFull() bool { return d.w < d.size }

// writeByte writes c to the end of the window
func (d *decodeReader) writeByte(c byte) {
	d.win[d.w] = c
	d.w++
}

// growWindow doubles the window capacity, preserving every byte written so
// far. It is called at a fill boundary where the used segment occupies the
// whole buffer ([0, d.size]), so a plain copy keeps the linear coordinate
// layout. It returns false once the advertised dictionary cap is reached;
// the caller then wraps the circular window instead.
func (d *decodeReader) growWindow() bool {
	old := d.size
	if old == 0 || (d.maxWin > 0 && old >= d.maxWin) {
		return false
	}
	n := old * 2
	if n <= old { // integer overflow
		return false
	}
	if d.maxWin > 0 && n > d.maxWin {
		n = d.maxWin
	}
	if n <= old {
		return false
	}
	b := make([]byte, n)
	copy(b, d.win)
	d.win = b
	d.size = n
	return true
}

// copyBytes copies length bytes located offset bytes behind the write end to
// the end of the window, reproducing the overlapping byte-by-byte LZ copy
// semantics. The portion that does not fit before the physical buffer end is
// saved in d.len/d.off and replayed by fill after the window grows or wraps.
// Malformed lengths or offsets that cannot be addressed by the window return
// an error instead of causing an index-out-of-range panic.
func (d *decodeReader) copyBytes(length, offset int) error {
	if length < 0 || offset < 0 {
		return ErrInvalidFileBlock
	}
	if length == 0 {
		d.len = 0
		d.off = offset
		return nil
	}
	// Valid RAR match lengths are a few thousand bytes at most and offsets
	// never exceed the dictionary (window) size.
	if length >= d.size || offset > d.size {
		return ErrInvalidFileBlock
	}
	length %= d.size
	wend := min(d.w+length, d.size)
	i := (d.w - offset) % d.size
	if i < 0 {
		// d.w and offset are both within [0, d.size], so a negative modulo
		// only happens when the source wraps around the ring.
		i += d.size
	}
	if i == d.w {
		length -= wend - d.w
		d.w = wend
		i = 0
	} else if i > d.w {
		n := copy(d.win[d.w:wend], d.win[i:])
		d.w += n
		length -= n
		i = 0
	}
	for d.w < wend {
		n := copy(d.win[d.w:wend], d.win[i:d.w])
		d.w += n
		length -= n
		i += n
	}
	// save possible overflow for later fill()
	d.len = length
	d.off = offset
	return nil
}

// ensureWindowSize grows the dynamic window until its capacity is at least n
// bytes, or until the advertised dictionary cap is reached.
func (d *decodeReader) ensureWindowSize(n int) error {
	for d.size < n {
		if !d.growWindow() {
			return ErrInvalidFilter
		}
	}
	return nil
}

// queueFilter adds a filterBlock to the end decodeReader's filters.
func (d *decodeReader) queueFilter(f *filterBlock) error {
	if len(d.fl) >= maxQueuedFilters {
		return ErrTooManyFilters
	}
	// make offset relative to read index (from write index)
	f.offset += d.w - d.r
	// make offset relative to previous filter in list
	for _, fb := range d.fl {
		if f.offset < fb.offset {
			// filter block must not start before previous filter
			return ErrInvalidFilter
		}
		f.offset -= fb.offset
	}
	// The window starts small and grows on demand. Make sure its capacity
	// covers the filter block span before ring-wrapping the coordinates;
	// otherwise the modulo below would truncate a filter longer than the
	// current window (e.g. a 30 KB filter in a 16 KB starting window).
	if err := d.ensureWindowSize(f.length); err != nil {
		return err
	}
	if f.offset > d.size {
		if err := d.ensureWindowSize(f.offset); err != nil {
			return err
		}
	}
	// offset & length must be < window size
	f.offset %= d.size
	if f.offset < 0 {
		f.offset += d.size
	}
	f.length %= d.size
	if f.length < 0 {
		f.length += d.size
	}
	d.fl = append(d.fl, f)
	return nil
}

func (d *decodeReader) readErr() error {
	err := d.err
	d.err = nil
	return err
}

// fill the decodeReader window
func (d *decodeReader) fill() error {
	if d.err != nil {
		return d.readErr()
	}
	if d.w == d.size {
		if d.growWindow() {
			// The window grew while the accumulated stream is still laid
			// out linearly; replay the tail of a copy that crossed the old
			// end so it continues at the new write position.
			if d.len > 0 {
				if err := d.copyBytes(d.len, d.off); err != nil {
					return err
				}
			}
		} else {
			// dictionary cap reached: wrap to beginning of buffer
			d.r = 0
			d.w = 0
			if d.len > 0 {
				if err := d.copyBytes(d.len, d.off); err != nil {
					return err
				}
			}
		}
	}
	d.err = d.dec.fill(d) // fill window using decoder
	if d.w == d.r {
		return d.readErr()
	}
	return nil
}

// bufBytes returns n bytes from the window in a new buffer.
func (d *decodeReader) bufBytes(n int) ([]byte, error) {
	if cap(d.buf) < n {
		d.buf = make([]byte, n)
	}
	// copy into buffer
	ns := 0
	for {
		nn := copy(d.buf[ns:n], d.win[d.r:d.w])
		d.r += nn
		ns += nn
		if ns == n {
			break
		}
		if err := d.fill(); err != nil {
			return nil, err
		}
	}
	return d.buf[:n], nil
}

// processFilters processes any filters valid at the current read index
// and returns the output in outbuf.
func (d *decodeReader) processFilters() ([]byte, error) {
	f := d.fl[0]
	flen := f.length

	// get filter input
	b, err := d.bufBytes(flen)
	if err != nil {
		return nil, err
	}
	for {
		d.fl = d.fl[1:]
		// run filter passing buffer and total bytes read so far
		b, err = f.filter(b, d.tot)
		if err != nil {
			return nil, err
		}
		if len(d.fl) == 0 {
			d.fl = nil
			return b, nil
		}
		// get next filter
		f = d.fl[0]
		if f.offset != 0 {
			// next filter not at current offset
			f.offset -= flen
			return b, nil
		}
		if f.length != len(b) {
			return nil, ErrInvalidFilter
		}
	}
}

// decode fills the window, processes filters and sets outbuf to the current valid output.
func (d *decodeReader) decode() error {
	// fill window if needed
	if d.w == d.r {
		err := d.fill()
		if err != nil {
			return err
		}
	}
	n := d.w - d.r

	// return current unread bytes if there are no filters
	if len(d.fl) == 0 {
		d.outbuf = d.win[d.r:d.w]
		d.r = d.w
		d.tot += int64(n)
		return nil
	}

	// check filters
	f := d.fl[0]
	if f.offset < 0 {
		return ErrInvalidFilter
	}
	if f.offset > 0 {
		// filter not at current read index, output bytes before it
		n = min(f.offset, n)
		d.outbuf = d.win[d.r : d.r+n]
		d.r += n
		f.offset -= n
		d.tot += int64(n)
		return nil
	}

	// process filters at current index
	var err error
	d.outbuf, err = d.processFilters()
	if err != nil {
		return err
	}
	if cap(d.outbuf) > cap(d.buf) {
		// filter returned a larger buffer, cache it
		d.buf = d.outbuf
	}
	d.tot += int64(len(d.outbuf))
	return nil
}

// Read decodes data and stores it in p.
func (d *decodeReader) Read(p []byte) (int, error) {
	if len(d.outbuf) == 0 {
		err := d.decode()
		if err != nil {
			return 0, err
		}
		if len(d.outbuf) == 0 {
			// A decode cycle produced no output: the compressed stream is
			// corrupt (for example a zero-length filter block).
			return 0, ErrDecoderOutOfData
		}
	}
	n := copy(p, d.outbuf)
	d.outbuf = d.outbuf[n:]
	return n, nil
}

func (d *decodeReader) ReadByte() (byte, error) {
	if len(d.outbuf) == 0 {
		err := d.decode()
		if err != nil {
			return 0, err
		}
		if len(d.outbuf) == 0 {
			return 0, ErrDecoderOutOfData
		}
	}
	b := d.outbuf[0]
	d.outbuf = d.outbuf[1:]
	return b, nil
}

func (d *decodeReader) writeToN(w io.Writer, n int64) (int64, error) {
	if n == 0 {
		return 0, nil
	}
	var tot int64
	var err error
	for tot != n && err == nil {
		if len(d.outbuf) == 0 {
			err = d.decode()
			if err != nil {
				break
			}
			if len(d.outbuf) == 0 {
				err = ErrDecoderOutOfData
				break
			}
		}
		buf := d.outbuf
		if n > 0 {
			todo := n - tot
			if todo < int64(len(buf)) {
				buf = buf[:todo]
			}
		}
		var l int
		l, err = w.Write(buf)
		tot += int64(l)
		d.outbuf = d.outbuf[l:]
	}
	if n < 0 && err == io.EOF {
		err = nil
	}
	return tot, err
}

func (d *decodeReader) WriteTo(w io.Writer) (int64, error) {
	return d.writeToN(w, -1)
}

func (d *decodeReader) nextFile() (*fileBlockList, error) {
	if d.solid {
		_, err := io.Copy(io.Discard, d)
		if err != nil {
			return nil, err
		}
	}
	return d.archiveFile.nextFile()
}
