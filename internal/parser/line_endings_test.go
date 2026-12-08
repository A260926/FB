package parser

import (
	"errors"
	"io"
	"strings"
	"testing"
)

// pausableReader returns its data in the given order, reporting zero-byte
// reads (with a nil error) as requested, to emulate readers that occasionally
// make no progress.
type pausableReader struct {
	chunks []string
	zeros  int
}

func (p *pausableReader) Read(b []byte) (int, error) {
	if p.zeros > 0 {
		p.zeros--
		return 0, nil
	}
	if len(p.chunks) == 0 {
		return 0, io.EOF
	}
	n := copy(b, p.chunks[0])
	if n == len(p.chunks[0]) {
		p.chunks = p.chunks[1:]
	} else {
		p.chunks[0] = p.chunks[0][n:]
	}
	return n, nil
}

// TestParserCRLFSplitWithZeroReads verifies that a CR that ends the available
// data is not misread as a blank line when the following LF arrives only after
// a zero-byte read.
func TestParserCRLFSplitWithZeroReads(t *testing.T) {
	t.Parallel()

	// "data: a\r" then nothing, then "\n" then the rest of the event.
	r := &pausableReader{chunks: []string{"data: a\r", "\n\r", "\ndata: b\r\n\r\n"}, zeros: 2}

	p := New(r)
	var fields []Field
	for f := (Field{}); p.Next(&f); {
		fields = append(fields, f)
	}
	if err := p.Err(); !errors.Is(err, io.EOF) {
		t.Fatalf("unexpected error: %v", err)
	}

	expected := []Field{
		{Name: FieldNameData, Value: "a"},
		{},
		{Name: FieldNameData, Value: "b"},
		{},
	}
	if len(fields) != len(expected) {
		t.Fatalf("wrong fields: %v", fields)
	}
	for i := range expected {
		if fields[i] != expected[i] {
			t.Fatalf("field %d: got %v, want %v", i, fields[i], expected[i])
		}
	}
}

// TestParserLoneCROnly checks that a stream using only "\r" line endings
// produces the same events as one using "\n".
func TestParserLoneCROnly(t *testing.T) {
	t.Parallel()

	lf := "event: x\nid: 1\ndata: a\ndata: b\n\n"
	cr := strings.ReplaceAll(lf, "\n", "\r")

	lfFields, lfErr := parseAll(t, strings.NewReader(lf))
	crFields, crErr := parseAll(t, strings.NewReader(cr))

	if !errors.Is(lfErr, io.EOF) || !errors.Is(crErr, io.EOF) {
		t.Fatalf("unexpected errors: %v, %v", lfErr, crErr)
	}
	if len(lfFields) != len(crFields) {
		t.Fatalf("different number of fields: %d vs %d", len(lfFields), len(crFields))
	}
	for i := range lfFields {
		if lfFields[i] != crFields[i] {
			t.Fatalf("field %d differs: %v vs %v", i, lfFields[i], crFields[i])
		}
	}
}
