package lineprotocol

import (
	"fmt"
	"io"
	"time"
	"unicode/utf8"
)

const (
	// When the buffer is grown, it will be grown by a minimum of 8K.
	minGrow = 8192

	// The buffer will be grown if there's less than minRead space available
	// to read into.
	minRead = minGrow / 2

	// maxSlide is the maximum number of bytes that will
	// be copied to the start of the buffer when reset is called.
	// This is a trade-off between copy overhead and the likelihood
	// that a complete line-protocol entry will fit into this size.
	maxSlide = 256

	// windowSize is the fixed size of the sliding read window used for
	// streaming decodes. The window is compacted in place rather than
	// grown without bound, so the decoder's own memory use stays bounded
	// no matter how long a comment block, bad line remainder or skipped
	// field value is.
	windowSize = minGrow
)

var (
	// Note: in some places we hard-code a single space in the source for efficency.
	fieldSeparatorSpace = newByteSet(" ")

	whitespace            = fieldSeparatorSpace.union(newByteSet("\r\n"))
	tagKeyChars           = newByteSet(",=").union(whitespace).union(nonPrintable).invert()
	tagKeyEscapes         = newEscaper(",= ")
	nonPrintable          = newByteSetRange(0, 31).union(newByteSet("\x7f"))
	eolChars              = newByteSet("\r\n")
	measurementChars      = newByteSet(", ").union(nonPrintable).invert()
	measurementEscapes    = newEscaper(" ,")
	tagValChars           = newByteSet(",=").union(whitespace).union(nonPrintable).invert()
	tagValEscapes         = newEscaper(", =")
	fieldKeyChars         = tagKeyChars
	fieldKeyEscapes       = tagKeyEscapes
	fieldStringValChars   = newByteSet(`"`).invert()
	fieldStringValEscapes = newEscaper("\\\"\n\r\t")
	fieldValChars         = newByteSet(",").union(whitespace).invert()
	timeChars             = newByteSet("-0123456789")
	commentChars          = nonPrintable.invert().without(eolChars)
	notEOL                = eolChars.invert()
	notNewline            = newByteSet("\n").invert()
)

// Decoder implements low level parsing of a set of line-protocol entries.
//
// Decoder methods must be called in the same order that their respective
// sections appear in a line-protocol entry. See the documentation on the
// Decoder.Next method for details.
type Decoder struct {
	// rd holds the reader, if any. If there is no reader,
	// complete will be true.
	rd io.Reader

	// buf holds data that's been read. For reader-backed decoders it is
	// a fixed-size sliding window; for byte-slice decoders it references
	// the supplied slice directly.
	buf []byte

	// r0 holds the earliest read position in buf used as the origin for
	// the legacy relative offsets returned by the low-level take methods.
	r0 int

	// r1 holds the read position in buf. Data in buf[r1:] is next to be
	// read. Data in buf[len(buf):cap(buf)] is available for reading into.
	r1 int

	// complete holds whether the data in buffer
	// is known to be all the data that's available.
	complete bool

	// section holds the current section of the entry that's being
	// read.
	section section

	// skipping holds whether we will need
	// to return the values that we're decoding.
	skipping bool

	// escBuf holds a buffer for unescaped characters (and, for the
	// non-skipping token scans, the assembled token bytes).
	escBuf []byte

	// line holds the line number corresponding to the character at buf[r1].
	line int64

	// column holds the one-based byte column corresponding to the
	// character at buf[r1] (or the next column if r1 == len(buf)).
	column int

	// commentErr holds a syntax error for a malformed comment that was
	// detected while skipping empty lines. The error is returned by the
	// next Measurement call, preserving the historical recovery flow.
	commentErr error

	// timePos holds the position of the timestamp most recently scanned
	// by TimeBytes, used by Time when re-wrapping a value parse error.
	timePos srcPos

	// lastValuePos holds the position of the field value most recently
	// parsed by NextFieldBytes, used by NextField when wrapping a value
	// parse error.
	lastValuePos srcPos

	// windowGen is incremented whenever the sliding window is compacted;
	// scanners use it to tell whether a token crossed a compaction.
	windowGen int

	// immutable is true for decoders created with NewDecoderWithBytes:
	// buf references the caller's complete input and is never refilled or
	// compacted, so token slices can alias it directly and remain stable.
	immutable bool

	// err holds any non-EOF error that was returned from rd.
	err error
}

// srcPos is a byte position in the input stream. Line is one-based and
// Column is a one-based byte column (UTF-8 continuation bytes count).
type srcPos struct {
	line   int64
	column int
}

// NewDecoder returns a decoder that splits the line-protocol text
// inside buf.
func NewDecoderWithBytes(buf []byte) *Decoder {
	return &Decoder{
		buf:       buf,
		complete:  true,
		immutable: true,
		section:   endSection,
		line:      1,
		column:    1,
	}
}

// NewDecoder returns a decoder that reads from the given reader.
func NewDecoder(r io.Reader) *Decoder {
	return &Decoder{
		rd:      r,
		escBuf:  make([]byte, 0, 512),
		section: endSection,
		line:    1,
		column:  1,
	}
}

// Next advances to the next entry, and reports whether there is an
// entry available. Syntax errors on individual lines do not cause this
// to return false (the decoder attempts to recover from badly
// formatted lines), but I/O errors do. Call d.Err to discover if there
// was any I/O error. Syntax errors are returned as *DecoderError
// errors from Decoder methods.
//
// After calling Next, the various components of a line can be retrieved
// by calling Measurement, NextTag, NextField and Time in that order
// (the same order that the components are held in the entry).
//
// IMPORTANT NOTE: the byte slices returned by the Decoder methods are
// only valid until the next call to any other Decode method.
//
// Decoder will skip earlier components if a later method is called,
// but it doesn't retain the entire entry, so it cannot go backwards.
//
// For example, to retrieve only the timestamp of all lines, this suffices:
//
//	for d.Next() {
//		timestamp, err := d.TimeBytes()
//	}
func (d *Decoder) Next() bool {
	if _, err := d.advanceToSection(endSection); err != nil {
		// There was a syntax error and the line might not be
		// fully consumed, so make sure that we do actually
		// consume the rest of the line. This relies on the fact
		// that when we return a syntax error, we abandon the
		// rest of the line by going to newlineSection. If we
		// changed that behaviour (for example to allow obtaining
		// multiple errors per line), then we might need to loop here.
		d.advanceToSection(endSection)
	}
	d.skipEmptyLines()
	d.section = measurementSection
	return d.ensure(1)
}

// Err returns any I/O error encountered when reading
// entries. If d was created with NewDecoderWithBytes,
// Err will always return nil.
func (d *Decoder) Err() error {
	return d.err
}

// Measurement returns the measurement name. It returns nil
// unless called before NextTag, NextField or Time.
func (d *Decoder) Measurement() ([]byte, error) {
	if ok, err := d.advanceToSection(measurementSection); err != nil {
		return nil, err
	} else if !ok {
		return nil, nil
	}
	if d.commentErr != nil {
		err := d.commentErr
		d.commentErr = nil
		// The error was detected while skipping the comment and the
		// read point is left at the first invalid character; recover
		// by consuming the remainder of the line on the next Next.
		d.section = newlineSection
		return nil, err
	}
	d.reset()
	res := d.scanToken(measurementChars, &measurementEscapes.revTable, false)
	if res.err != nil {
		return nil, res.err
	}
	measure := res.data
	if len(measure) == 0 {
		if !d.ensure(1) {
			return nil, d.syntaxErrorAt(res.start, "no measurement name found")
		}
		return nil, d.syntaxErrorAt(res.start, "invalid character %q found at start of measurement name", d.at(0))
	}
	if measure[0] == '#' {
		// Comments are usually skipped earlier but if a comment contains invalid white space,
		// there's no way for the comment-parsing code to return an error, so instead
		// the read point is set to the start of the comment and we hit this case.
		// TODO find the actual invalid character to give a more accurate position.
		return nil, d.syntaxErrorAt(res.start, "invalid character found in comment line")
	}
	if err := d.advanceTagComma(); err != nil {
		return nil, err
	}
	d.section = tagSection
	return measure, nil
}

// NextTag returns the next tag in the entry.
// If there are no more tags, it returns nil, nil, nil.
// Note that this must be called before NextField because
// tags precede fields in the line-protocol entry.
func (d *Decoder) NextTag() (key, value []byte, err error) {
	if ok, err := d.advanceToSection(tagSection); err != nil {
		return nil, nil, err
	} else if !ok {
		return nil, nil, nil
	}
	if d.ensure(1) && d.at(0) == ' ' {
		d.discardc(' ')
		d.section = fieldSection
		return nil, nil, nil
	}
	keyRes := d.scanToken(tagKeyChars, &tagKeyEscapes.revTable, d.skipping)
	if keyRes.err != nil {
		return nil, nil, keyRes.err
	}
	tagKey := keyRes.data
	if keyRes.length == 0 || !d.ensure(1) || d.at(0) != '=' {
		hasKey := keyRes.length != 0
		eof := !d.ensure(1)
		hasEquals := !eof && d.at(0) == '='
		switch {
		case eof && !hasKey:
			return nil, nil, d.syntaxErrorAt(keyRes.start, "expected tag key or field but found end of input instead")
		case eof:
			return nil, nil, d.syntaxErrorAt(keyRes.start, "expected '=' after tag key %q, but got end of input instead", tagKey)
		case hasKey:
			return nil, nil, d.syntaxErrorAt(keyRes.start, "expected '=' after tag key %q, but got %q instead", tagKey, d.at(0))
		case hasEquals:
			return nil, nil, d.syntaxErrorAt(keyRes.start, "empty tag key")
		default:
			return nil, nil, d.syntaxErrorAt(keyRes.start, "expected tag key or field but found %q instead", d.at(0))
		}
	}
	d.advance(1)
	valRes := d.scanToken(tagValChars, &tagValEscapes.revTable, d.skipping)
	if valRes.err != nil {
		return nil, nil, valRes.err
	}
	tagVal := valRes.data
	if valRes.length == 0 {
		return nil, nil, d.syntaxErrorAt(valRes.start, "expected tag value after tag key %q, but none found", tagKey)
	}
	if !d.ensure(1) {
		// There's no more data after the tag value. Instead of returning an error
		// immediately, advance to the field section and return the tag and value.
		// This means that we'll see all the tags even when there's no value,
		// and it also allows a client to parse the tags in isolation even when there
		// are no keys. We'll return an error if the client tries to read values from here.
		d.section = fieldSection
		return tagKey, tagVal, nil
	}
	if err := d.advanceTagComma(); err != nil {
		return nil, nil, err
	}
	return tagKey, tagVal, nil
}

// advanceTagComma consumes a comma after a measurement
// or a tag value, making sure it's not followed by whitespace.
func (d *Decoder) advanceTagComma() error {
	if !d.ensure(1) {
		return nil
	}
	if d.at(0) != ',' {
		return nil
	}
	// If there's a comma, there's a tag, so check that there's the start
	// of a tag name there.
	d.advance(1)
	if !d.ensure(1) {
		return d.syntaxErrorAt(d.here(), "expected tag key after comma; got end of input")
	}
	if whitespace.get(d.at(0)) {
		return d.syntaxErrorAt(d.here(), "expected tag key after comma; got white space instead")
	}
	return nil
}

// NextFieldBytes returns the next field in the entry.
// If there are no more fields, it returns all zero values.
// Note that this must be called before Time because
// fields precede the timestamp in the line-protocol entry.
//
// The returned value slice may not be valid: to
// check its validity, use NewValueFromBytes(kind, value), or use NextField.
func (d *Decoder) NextFieldBytes() (key []byte, kind ValueKind, value []byte, err error) {
	if ok, err := d.advanceToSection(fieldSection); err != nil {
		return nil, Unknown, nil, err
	} else if !ok {
		return nil, Unknown, nil, nil
	}
	keyRes := d.scanToken(fieldKeyChars, &fieldKeyEscapes.revTable, d.skipping)
	if keyRes.err != nil {
		return nil, Unknown, nil, keyRes.err
	}
	fieldKey := keyRes.data
	if keyRes.length == 0 {
		if !d.ensure(1) {
			return nil, Unknown, nil, d.syntaxErrorAt(keyRes.start, "expected field key but none found")
		}
		return nil, Unknown, nil, d.syntaxErrorAt(keyRes.start, "invalid character %q found at start of field key", d.at(0))
	}
	if !d.ensure(1) {
		return nil, Unknown, nil, d.syntaxErrorAt(d.here(), "want '=' after field key %q, found end of input", fieldKey)
	}
	if nextc := d.at(0); nextc != '=' {
		return nil, Unknown, nil, d.syntaxErrorAt(d.here(), "want '=' after field key %q, found %q", fieldKey, nextc)
	}
	d.advance(1)
	valuePos := d.here()
	d.lastValuePos = valuePos
	if !d.ensure(1) {
		return nil, Unknown, nil, d.syntaxErrorAt(valuePos, "expected value for field %q, found end of input", fieldKey)
	}
	var fieldVal []byte
	var fieldKind ValueKind
	switch d.at(0) {
	case '"':
		// Position of the opening quote, used for the missing-closing-quote error.
		quotePos := d.here()
		// Skip leading quote.
		d.advance(1)
		valRes := d.scanToken(fieldStringValChars, &fieldStringValEscapes.revTable, d.skipping)
		if valRes.err != nil {
			return nil, Unknown, nil, valRes.err
		}
		fieldVal = valRes.data
		fieldKind = String
		if !d.ensure(1) {
			return nil, Unknown, nil, d.syntaxErrorAt(quotePos, "expected closing quote for string field %q, found end of input", fieldKey)
		}
		if d.at(0) != '"' {
			// This can't happen, as all characters are allowed in a string.
			return nil, Unknown, nil, d.syntaxErrorAt(quotePos, "unexpected string termination")
		}
		// Skip trailing quote
		d.advance(1)
	case 't', 'T', 'f', 'F':
		res := d.scanToken(fieldValChars, nil, d.skipping)
		if res.err != nil {
			return nil, Unknown, nil, res.err
		}
		fieldVal = res.data
		fieldKind = Bool
	case '-', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '.':
		res := d.scanToken(fieldValChars, nil, d.skipping)
		if res.err != nil {
			return nil, Unknown, nil, res.err
		}
		fieldVal = res.data
		// The type suffix is the final consumed byte; tracking it in the
		// scanner keeps classification correct even for dry scans whose
		// token crossed a window compaction.
		switch res.last {
		case 'i':
			fieldKind = Int
			if len(fieldVal) > 0 {
				fieldVal = fieldVal[:len(fieldVal)-1]
			}
		case 'u':
			fieldKind = Uint
			if len(fieldVal) > 0 {
				fieldVal = fieldVal[:len(fieldVal)-1]
			}
		default:
			fieldKind = Float
		}
	case ' ', ',':
		return nil, Unknown, nil, d.syntaxErrorAt(d.here(), "missing field value for field %q", fieldKey)
	default:
		res := d.scanToken(fieldValChars, nil, d.skipping)
		if res.err != nil {
			return nil, Unknown, nil, res.err
		}
		return nil, Unknown, nil, d.syntaxErrorAt(res.start, "value for field %q (%q) has unrecognized type", fieldKey, res.data)
	}
	if !d.ensure(1) {
		d.section = endSection
		return fieldKey, fieldKind, fieldVal, nil
	}
	nextc := d.at(0)
	if nextc == ',' {
		d.advance(1)
		return fieldKey, fieldKind, fieldVal, nil
	}
	if !whitespace.get(nextc) {
		return nil, Unknown, nil, d.syntaxErrorAt(d.here(), "unexpected character %q after field %q", nextc, fieldKey)
	}
	d.discardc(' ')
	if d.takeEOL() {
		d.section = endSection
		return fieldKey, fieldKind, fieldVal, nil
	}
	d.section = timeSection
	return fieldKey, fieldKind, fieldVal, nil
}

// NextField is a wrapper around NextFieldBytes that parses
// the field value. Note: the returned value is only valid
// until the next call method call on Decoder because when
// it's a string, it refers to an internal buffer.
//
// If the value cannot be parsed because it's out of range
// (as opposed to being syntactically invalid),
// the errors.Is(err, ErrValueOutOfRange) will return true.
func (d *Decoder) NextField() (key []byte, val Value, err error) {
	// Even though NextFieldBytes calls advanceToSection,
	// we need to call it here too so that we know exactly where
	// the field starts so that startIndex is accurate.
	if ok, err := d.advanceToSection(fieldSection); err != nil {
		return nil, Value{}, err
	} else if !ok {
		return nil, Value{}, nil
	}
	key, kind, data, err := d.NextFieldBytes()
	if err != nil || key == nil {
		return nil, Value{}, err
	}

	v, err := newValueFromBytes(kind, data, false)
	if err != nil {
		// We want to produce an error that points to where the field
		// location, but NextFieldBytes has read past that. The position
		// of the start of the value (after the key and '=') was recorded
		// by NextFieldBytes.
		return nil, Value{}, d.syntaxErrorAt(d.lastValuePos, "cannot parse value for field key %q: %w", key, err)
	}
	return key, v, nil
}

// TimeBytes returns the timestamp of the entry as a byte slice.
// If there is no timestamp, it returns nil, nil.
func (d *Decoder) TimeBytes() ([]byte, error) {
	if ok, err := d.advanceToSection(timeSection); err != nil {
		return nil, err
	} else if !ok {
		return nil, nil
	}
	start := d.here()
	d.timePos = start
	res := d.scanToken(timeChars, nil, false)
	timeBytes := res.data
	if len(timeBytes) == 0 {
		d.section = endSection
		timeBytes = nil
	}
	if !d.ensure(1) {
		d.section = endSection
		return timeBytes, nil
	}
	if !whitespace.get(d.at(0)) {
		// Absorb the rest of the line so that we get a better error.
		rest := d.scanToken(notEOL, nil, false)
		bad := make([]byte, 0, len(timeBytes)+len(rest.data))
		bad = append(bad, timeBytes...)
		bad = append(bad, rest.data...)
		return nil, d.syntaxErrorAt(start, "invalid timestamp (%q)", bad)
	}
	d.discardc(' ')
	if !d.ensure(1) {
		d.section = endSection
		return timeBytes, nil
	}
	if !d.takeEOL() {
		extraStart := d.here()
		extra := d.scanToken(notEOL, nil, false)
		return nil, d.syntaxErrorAt(extraStart, "unexpected text after timestamp (%q)", extra.data)
	}
	d.section = endSection
	return timeBytes, nil
}

// Time is a wrapper around TimeBytes that returns the timestamp
// assuming the given precision.
func (d *Decoder) Time(prec Precision, defaultTime time.Time) (time.Time, error) {
	// Even though TimeBytes calls advanceToSection,
	// we need to call it here too so that we know exactly where
	// the timestamp starts so that start is accurate.
	if ok, err := d.advanceToSection(timeSection); err != nil {
		return time.Time{}, err
	} else if !ok {
		return defaultTime.Truncate(prec.Duration()), err
	}
	data, err := d.TimeBytes()
	if err != nil {
		return time.Time{}, err
	}
	if data == nil {
		return defaultTime.Truncate(prec.Duration()), nil
	}
	ts, err := parseIntBytes(data, 10, 64)
	if err != nil {
		return time.Time{}, d.syntaxErrorAt(d.timePos, "invalid timestamp (%q): %w", data, maybeOutOfRange(err, "invalid syntax"))
	}
	ns, ok := prec.asNanoseconds(ts)
	if !ok {
		return time.Time{}, d.syntaxErrorAt(d.timePos, "invalid timestamp (%q): %w", data, ErrValueOutOfRange)
	}
	return time.Unix(0, ns), nil
}

// takeEOL consumes input up until the next end of line. It reports
// whether an end-of-line was consumed. A lone carriage return that is
// not followed by a newline is left in place and reported as not EOL.
func (d *Decoder) takeEOL() bool {
	if !d.ensure(1) {
		// End of input.
		return true
	}
	switch d.at(0) {
	case '\n':
		// Regular NL.
		d.advance(1)
		return true
	case '\r':
		if !d.ensure(2) {
			// CR at end of input.
			d.advance(1)
			return true
		}
		if d.at(1) == '\n' {
			// CR-NL
			d.advance(2)
			return true
		}
	}
	return false
}

// consumeLine is used to recover from errors by reading an entire
// line even if it contains invalid characters.
func (d *Decoder) consumeLine() {
	// Discard everything up to and including the next newline, using
	// the bounded window so that an arbitrarily long bad line remainder
	// does not make the decoder allocate proportional to its length.
	for d.ensure(1) {
		if d.at(0) == '\n' {
			break
		}
		d.advance(1)
	}
	if d.ensure(1) && d.at(0) == '\n' {
		d.advance(1)
	}
	d.reset()
	d.section = endSection
}

func (d *Decoder) skipEmptyLines() {
	for {
		d.discardc(' ')
		if !d.ensure(1) {
			return
		}
		switch d.at(0) {
		case '#':
			// Found a comment. Scan the comment body without retaining
			// it; the scanner is bounded and never accumulates.
			start := d.here()
			res := d.scanToken(commentChars, nil, true)
			if res.err != nil {
				// Should not happen for a plain set scan, but preserve
				// the error path just in case.
				d.commentErr = res.err
				return
			}
			if !d.ensure(1) {
				// Comment runs to end of input without an end of line.
				return
			}
			if c := d.at(0); c == '\n' || c == '\r' {
				if d.takeEOL() {
					continue
				}
			}
			// The comment contains a character outside commentChars
			// (a control character, or a solitary carriage return).
			// Record the error at the start of the comment and leave the
			// read point at the invalid character so that error recovery
			// consumes the remainder of the line.
			d.commentErr = d.syntaxErrorAt(start, "invalid character found in comment line")
			return
		case '\n':
			d.advance(1)
		case '\r':
			if !d.takeEOL() {
				// Solitary carriage return.
				// Leave it there and next section will return an error.
				return
			}
		default:
			return
		}
	}
}

func (d *Decoder) advanceToSection(section section) (bool, error) {
	if d.section == section {
		return true, nil
	}
	if d.section > section {
		return false, nil
	}
	// Enable skipping to avoid unnecessary unescaping work.
	d.skipping = true
	for d.section < section {
		if err := d.consumeSection(); err != nil {
			d.skipping = false
			return false, err
		}
	}
	d.skipping = false
	return d.section == section, nil
}

//go:generate stringer -type section

// section represents one decoder section of a line-protocol entry.
// An entry consists of a measurement (measurementSection),
// an optional set of tags (tagSection), one or more fields (fieldSection)
// and an option timestamp (timeSection).
type section byte

const (
	measurementSection section = iota
	tagSection
	fieldSection
	timeSection

	// newlineSection represents the newline at the end of the line.
	// This section also absorbs any invalid characters at the end
	// of the line - it's used as a recovery state if we find an error
	// when parsing an earlier part of an entry.
	newlineSection

	// endSection represents the end of an entry. When we're at this
	// stage, calling More will cycle back to measurementSection again.
	endSection
)

func (d *Decoder) consumeSection() error {
	switch d.section {
	case measurementSection:
		_, err := d.Measurement()
		return err
	case tagSection:
		for {
			key, _, err := d.NextTag()
			if err != nil || key == nil {
				return err
			}
		}
	case fieldSection:
		for {
			key, _, _, err := d.NextFieldBytes()
			if err != nil || key == nil {
				return err
			}
		}
	case timeSection:
		_, err := d.TimeBytes()
		return err
	case newlineSection:
		d.consumeLine()
		return nil
	default:
		return nil
	}
}

// scanResult is the result of a token scan.
type scanResult struct {
	// data holds the token bytes to hand to the parser. For a
	// non-skipping scan it is an assembled slice in d.escBuf; for a dry
	// (section-skipping) scan it is a contiguous slice into the window
	// when the token did not cross a compaction, or a best-effort suffix
	// of the current window otherwise.
	data []byte

	// start is the position of the first token byte.
	start srcPos

	// offset is the legacy offset of the token start relative to d.r0,
	// as returned by the low-level takeEsc method used by the tests.
	offset int

	// length is the number of raw input bytes consumed by the token.
	length int

	// last is the last consumed raw byte of the token.
	last byte

	// err is a syntax error detected while scanning (currently only
	// invalid UTF-8).
	err error
}

// take returns the next slice of bytes that are in the given set
// reading more data as needed. It updates d.r1.
//
// Note: we assume that the set never contains the newline
// character because newlines can only occur when explicitly
// allowed (in string field values and at the end of an entry),
// so we don't need to update d.line here.
func (d *Decoder) take(set *byteSet) []byte {
	return d.scanToken(set, nil, d.skipping).data
}

// discardc is similar to take but just discards all the next consecutive
// occurrences of a single character.
func (d *Decoder) discardc(dc byte) {
	for {
		if !d.ensure(1) {
			break
		}
		if d.buf[d.r1] != dc {
			return
		}
		d.advance(1)
	}
}

// takeEsc is like take except that escaped characters also count as
// part of the set. The escapeTable determines which characters
// can be escaped.
//
// It returns the unescaped string (unless d.skipping is true, in which
// case the raw token is returned), and the offset of the start of the
// taken bytes relative to d.r0.
//
// It returns an error if the returned string contains an
// invalid UTF-8 sequence. The other return parameters are unaffected by this.
func (d *Decoder) takeEsc(set *byteSet, escapeTable *[256]byte) ([]byte, int, error) {
	res := d.scanToken(set, escapeTable, d.skipping)
	return res.data, res.offset, res.err
}

// scanToken scans a run of bytes accepted by set. When escapeTable is
// non-nil, backslash escapes are honoured using its reverse table, matching
// the historical takeEsc behaviour.
//
// When assemble is false (a dry scan used while skipping a whole section),
// token bytes are not accumulated into d.escBuf so that an arbitrarily
// long skipped value cannot make the decoder allocate in proportion to
// its length. The scanner still advances the cursor and tracks line and
// column accurately.
func (d *Decoder) scanToken(set *byteSet, escapeTable *[256]byte, dry bool) scanResult {
	start := d.here()
	offset := d.r1 - d.r0
	startEsc := len(d.escBuf)

	var res scanResult
	res.start = start
	res.offset = offset

	// contiguousStart records the cursor index of the token start in the
	// current window coordinates; it is only valid until a compaction.
	contigStart := d.r1
	gen := d.windowGen
	highBit := false
	usedEscape := false
	var lastC byte
	tokLen := 0

	finish := func() scanResult {
		compacted := d.windowGen != gen
		res.length = tokLen
		switch {
		case dry:
			if !compacted {
				// Dry scans return the raw token directly from the window.
				res.data = d.buf[contigStart:d.r1]
			} else if d.r1 > 0 {
				// The token crossed a compaction: the parser only needs
				// structural information while skipping a section, so
				// return the token suffix still present in the window.
				res.data = d.buf[:d.r1]
			}
		case d.immutable && !usedEscape && !compacted:
			// Byte-slice decoders own the complete input and never move
			// it; return the raw token as a stable alias, matching the
			// historical behaviour and keeping retained slices valid.
			res.data = d.buf[contigStart:d.r1]
		default:
			// Assembled (and unescaped, when escapes were processed)
			// token in the reusable escape buffer.
			res.data = d.escBuf[startEsc:]
		}
		res.last = lastC
		if highBit && res.data != nil && !utf8.Valid(res.data) {
			res.err = d.syntaxErrorAt(start, "invalid utf-8 sequence in token %q", res.data)
		}
		return res
	}

	for {
		if !d.ensure(1) {
			// End of input: any bytes already consumed are part of the token.
			return finish()
		}
		c := d.buf[d.r1]
		if c >= 0x80 {
			highBit = true
		}
		if escapeTable == nil || c != '\\' {
			if !set.get(c) {
				// We've found the end, so we're done here without consuming c.
				return finish()
			}
			d.advance(1)
			tokLen++
			if !dry {
				d.escBuf = append(d.escBuf, c)
			}
			lastC = c
			continue
		}
		// c is a backslash. We need the following byte to decide whether
		// it introduces a recognised escape.
		if !d.ensure(2) {
			// A trailing backslash with no following byte: leave the
			// backslash intact as a literal token byte.
			d.advance(1)
			tokLen++
			if !dry {
				d.escBuf = append(d.escBuf, c)
			}
			lastC = c
			return finish()
		}
		next := d.buf[d.r1+1]
		replc := escapeTable[next]
		if replc == 0 {
			// The backslash doesn't precede an escaped character, so it
			// stays intact and is treated as an ordinary set byte.
			d.advance(1)
			tokLen++
			if !dry {
				d.escBuf = append(d.escBuf, c)
			}
			lastC = c
			continue
		}
		// Recognised escape: consume the backslash and the escaped byte.
		d.advance(2)
		tokLen += 2
		usedEscape = true
		if !dry {
			d.escBuf = append(d.escBuf, replc)
		}
		lastC = next
	}
}

// here returns the position of the byte at the current read point.
func (d *Decoder) here() srcPos {
	return srcPos{line: d.line, column: d.column}
}

// at returns the byte at i bytes after the current read position.
// It assumes that the index has already been ensured.
// If there's no byte there, it returns zero.
func (d *Decoder) at(i int) byte {
	if d.r1+i < len(d.buf) {
		return d.buf[d.r1+i]
	}
	return 0
}

// reset discards all the data up to d.r1 and data in d.escBuf
func (d *Decoder) reset() {
	if unread := len(d.buf) - d.r1; unread == 0 {
		// No bytes in the buffer, so we can start from the beginning without
		// needing to copy anything (and get better cache behaviour too).
		d.buf = d.buf[:0]
		d.r1 = 0
	} else if !d.complete && unread <= maxSlide {
		// Slide the unread portion of the buffer to the
		// start so that when we read more data,
		// there's less chance that we'll need to grow the buffer.
		copy(d.buf, d.buf[d.r1:])
		d.r1 = 0
		d.buf = d.buf[:unread]
	}
	d.r0 = d.r1
	d.escBuf = d.escBuf[:0]
}

// advance advances the read point by n bytes, updating the tracked
// line and byte column for the consumed bytes.
// This should only be used when it's known that there
// are already n bytes available in the buffer.
func (d *Decoder) advance(n int) {
	for _, c := range d.buf[d.r1 : d.r1+n] {
		if c == '\n' {
			d.line++
			d.column = 1
		} else {
			d.column++
		}
	}
	d.r1 += n
}

// ensure ensures that there are at least n bytes available in
// d.buf[d.r1:], reading more bytes if necessary.
// It reports whether enough bytes are available.
func (d *Decoder) ensure(n int) bool {
	if d.r1+n <= len(d.buf) {
		// There are enough bytes available.
		return true
	}
	return d.ensure1(n)
}

// ensure1 is factored out of ensure so that ensure
// itself can be inlined.
func (d *Decoder) ensure1(n int) bool {
	for {
		if d.complete {
			// No possibility of more data.
			return false
		}
		d.readMore()
		if d.r1+n <= len(d.buf) {
			// There are enough bytes available.
			return true
		}
	}
}

// readMore reads more data into d.buf, keeping the buffer within a
// fixed-size sliding window by compacting consumed bytes in place.
func (d *Decoder) readMore() {
	if d.complete {
		return
	}
	if cap(d.buf) == 0 {
		d.buf = make([]byte, 0, windowSize)
	} else if cap(d.buf)-len(d.buf) < minRead {
		d.compactWindow()
	}
	n, err := d.rd.Read(d.buf[len(d.buf):cap(d.buf)])
	d.buf = d.buf[:len(d.buf)+n]
	if err == nil {
		return
	}
	d.complete = true
	if err != io.EOF {
		d.err = err
	}
}

// compactWindow moves the unconsumed suffix d.buf[d.r1:] to the start
// of the buffer, discarding consumed bytes. It keeps the backing array
// so that no allocation is required.
func (d *Decoder) compactWindow() {
	unread := len(d.buf) - d.r1
	if unread > 0 {
		copy(d.buf, d.buf[d.r1:len(d.buf)])
	}
	d.buf = d.buf[:unread]
	d.r1 = 0
	d.r0 = 0
	d.windowGen++
}

// syntaxErrorAt records a syntax error at the given source position
// and using the given fmt.Sprintf-formatted message.
func (d *Decoder) syntaxErrorAt(p srcPos, f string, a ...interface{}) error {
	// We'll recover from a syntax error by reading all bytes until
	// the next newline. We don't want to do that if we've already
	// just scanned the end of a line.
	if d.section != endSection {
		d.section = newlineSection
	}
	return &DecodeError{
		Line:   p.line,
		Column: p.column,
		Err:    fmt.Errorf(f, a...),
	}
}

// DecodeError represents an error when decoding a line-protocol entry.
type DecodeError struct {
	// Line holds the one-based index of the line where the error occurred.
	Line int64
	// Column holds the one-based index of the column (in bytes) where the error occurred.
	Column int
	// Err holds the underlying error.
	Err error
}

// Error implements the error interface.
func (e *DecodeError) Error() string {
	return fmt.Sprintf("at line %d:%d: %s", e.Line, e.Column, e.Err.Error())
}

// Unwrap implements error unwrapping so that the underlying
// error can be retrieved.
func (e *DecodeError) Unwrap() error {
	return e.Err
}
