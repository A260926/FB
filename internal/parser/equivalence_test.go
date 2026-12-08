package parser

import (
	"errors"
	"io"
	"reflect"
	"strings"
	"testing"
)

const fixtureText = `
event: scan
data: first chunk
data: second chunk
:comment
data: third chunk
id: 1

: comment
event: anotherScan
data: nice scan
id: 2
retry: 15


event: something glitched before why are there two newlines
data: still, here's some data: you deserve it

id: last
data: end
`

// TestFixtureEquivalent checks that the same stream, cut into pieces in every
// possible way for small sizes, produces the same fields and the same error.
func TestFixtureEquivalent(t *testing.T) {
	t.Parallel()

	want, wantErr := parseAll(t, strings.NewReader(fixtureText))

	for size := 1; size <= len(fixtureText); size++ {
		got, gotErr := parseAll(t, &chunkedReader{data: []byte(fixtureText), size: size})
		if !errors.Is(gotErr, wantErr) {
			t.Fatalf("size %d: wrong error: %v (want %v)", size, gotErr, wantErr)
		}
		if !reflect.DeepEqual(got, want) {
			t.Fatalf("size %d: wrong fields:\nreceived: %#v\nexpected: %#v", size, got, want)
		}
	}
}

// TestParserMixedLineEndingsSweep is the same as above, with the fixture's
// newlines replaced by a mix of "\n", "\r\n" and "\r".
func TestParserMixedLineEndingsSweep(t *testing.T) {
	t.Parallel()

	replacer := strings.NewReplacer("\n", "|")
	lineEndings := []string{"\n", "\r\n", "\r"}

	// Replace each newline with a cyclically chosen line ending.
	parts := strings.Split(replacer.Replace(fixtureText), "|")
	input := parts[0]
	for i, p := range parts[1:] {
		input += lineEndings[i%len(lineEndings)] + p
	}

	want, wantErr := parseAll(t, strings.NewReader(input))

	for size := 1; size <= len(input); size++ {
		got, gotErr := parseAll(t, &chunkedReader{data: []byte(input), size: size})
		if !errors.Is(gotErr, wantErr) {
			t.Fatalf("size %d: wrong error: %v (want %v)", size, gotErr, wantErr)
		}
		if !reflect.DeepEqual(got, want) {
			t.Fatalf("size %d: wrong fields:\nreceived: %#v\nexpected: %#v", size, got, want)
		}
	}
}

// TestParserErrorDropsPartialEvent checks that a partial event isn't handed to
// the caller when the reader fails: the error surfaces instead.
func TestParserErrorDropsPartialEvent(t *testing.T) {
	t.Parallel()

	readErr := errors.New("boom")

	// Some complete events followed by an incomplete one and a read error.
	r := io.MultiReader(
		strings.NewReader("data: a\n\ndata: b\n\ndata: partial\n"),
		&failingReader{err: readErr},
	)

	p := New(r)
	var fields []Field
	for f := (Field{}); p.Next(&f); {
		fields = append(fields, f)
	}

	if err := p.Err(); !errors.Is(err, readErr) {
		t.Fatalf("wrong error: %v", err)
	}

	// The second event's fields are parsed (they are complete), but the
	// partial third event must not produce any field, and in particular no
	// event boundary.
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

type failingReader struct{ err error }

func (f *failingReader) Read([]byte) (int, error) { return 0, f.err }
