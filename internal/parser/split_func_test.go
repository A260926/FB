package parser

import (
	"errors"
	"io"
	"reflect"
	"strings"
	"testing"
)

// chunkedReader hands out the given data in fixed-size pieces, so that newline
// sequences are split across reads in a controlled way.
type chunkedReader struct {
	data []byte
	size int
}

func (c *chunkedReader) Read(p []byte) (int, error) {
	if len(c.data) == 0 {
		return 0, io.EOF
	}
	n := min(c.size, len(c.data), len(p))
	copy(p, c.data[:n])
	c.data = c.data[n:]
	return n, nil
}

func parseAll(t *testing.T, r io.Reader) ([]Field, error) {
	t.Helper()

	p := New(r)
	var fields []Field
	for f := (Field{}); p.Next(&f); {
		fields = append(fields, f)
	}
	return fields, p.Err()
}

func TestParserLineEndings(t *testing.T) {
	t.Parallel()

	// The same logical event stream, written with each allowed line ending.
	input := "event: scan\nid: 1\ndata: first\ndata: second\n\n" +
		"event: another\ndata: third\r\nid: 2\r\n\r\n" +
		"data: lone\rid: 3\r\r"

	expected := []Field{
		{Name: FieldNameEvent, Value: "scan"},
		{Name: FieldNameID, Value: "1"},
		{Name: FieldNameData, Value: "first"},
		{Name: FieldNameData, Value: "second"},
		{},
		{Name: FieldNameEvent, Value: "another"},
		{Name: FieldNameData, Value: "third"},
		{Name: FieldNameID, Value: "2"},
		{},
		{Name: FieldNameData, Value: "lone"},
		{Name: FieldNameID, Value: "3"},
		{},
	}

	// Reading it in one piece must produce the expected fields.
	fields, err := parseAll(t, strings.NewReader(input))
	if !errors.Is(err, io.EOF) {
		t.Fatalf("unexpected error: %v", err)
	}
	if !reflect.DeepEqual(fields, expected) {
		t.Fatalf("wrong fields:\nreceived: %#v\nexpected: %#v", fields, expected)
	}

	// So must reading it in pieces of every size from 1 to the input length,
	// which splits CRLF sequences in every possible position.
	for size := 1; size <= len(input); size++ {
		fields, err := parseAll(t, &chunkedReader{data: []byte(input), size: size})
		if !errors.Is(err, io.EOF) {
			t.Fatalf("size %d: unexpected error: %v", size, err)
		}
		if !reflect.DeepEqual(fields, expected) {
			t.Fatalf("size %d: wrong fields:\nreceived: %#v\nexpected: %#v", size, fields, expected)
		}
	}
}

func TestParserLeadingBlankLines(t *testing.T) {
	t.Parallel()

	// Blank lines that don't terminate an event are ignored; a run of blank
	// lines terminating an event yields a single boundary.
	fields, err := parseAll(t, strings.NewReader("\n\n\ndata: a\n\n\n\ndata: b\r\n\r\n\r\n"))
	if !errors.Is(err, io.EOF) {
		t.Fatalf("unexpected error: %v", err)
	}

	expected := []Field{
		{Name: FieldNameData, Value: "a"},
		{},
		{Name: FieldNameData, Value: "b"},
		{},
	}
	if !reflect.DeepEqual(fields, expected) {
		t.Fatalf("wrong fields:\nreceived: %#v\nexpected: %#v", fields, expected)
	}
}
