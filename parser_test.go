// Copyright (c) quickfixengine.org  All rights reserved.
//
// This file may be distributed under the terms of the quickfixengine.org
// license as defined by quickfixengine.org and appearing in the file
// LICENSE included in the packaging of this file.
//
// This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING
// THE WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A
// PARTICULAR PURPOSE.
//
// See http://www.quickfixengine.org/LICENSE for licensing information.
//
// Contact ask@quickfixengine.org if any conditions of this licensing
// are not clear to you.

package quickfix

import (
	"io"
	"strings"
	"testing"
	"time"

	"github.com/stretchr/testify/suite"
)

// parserImmediateReader returns its data in one Read and then blocks forever.
// A parser must deliver a frame as soon as it is complete rather than waiting
// for the next chunk of input.
type parserImmediateReader struct {
	data []byte
	sent bool
}

func (r *parserImmediateReader) Read(p []byte) (int, error) {
	if !r.sent {
		r.sent = true
		n := copy(p, r.data)
		return n, nil
	}
	select {}
}

func BenchmarkParser_ReadMessage(b *testing.B) {
	stream := "8=FIXT.1.1\x019=111\x0135=D\x0134=4\x0149=TW\x0152=20140511-23:10:34\x0156=ISLD\x0111=ID\x0121=3\x0140=1\x0154=1\x0155=INTC\x0160=20140511-23:10:34\x0110=234\x018=FIXT.1.1\x019=95\x0135=D\x0134=5\x0149=TW\x0152=20140511-23:10:34\x0156=ISLD\x0111=ID\x0121=3\x0140=1\x0154=1\x0155=INTC\x0160=20140511-23:10:34\x0110=198\x01"

	for i := 0; i < b.N; i++ {
		reader := strings.NewReader(stream)
		parser := newParser(reader)
		_, _ = parser.ReadMessage()
	}
}

type ParserSuite struct {
	suite.Suite
	*parser
}

func TestParserSuite(t *testing.T) {
	suite.Run(t, new(ParserSuite))
}

func (s *ParserSuite) SetupTest() {
	s.parser = new(parser)
}

func (s *ParserSuite) TestInvalidNilLength() {
	stream := "8=\x019=\x01"
	s.reader = strings.NewReader(stream)
	_, err := s.ReadMessage()
	s.NotNil(err)
}

func (s *ParserSuite) TestOverflowLength() {
	stream := "8=\x019=9300000000000000000\x01"
	s.reader = strings.NewReader(stream)
	_, err := s.ReadMessage()
	s.NotNil(err)
}

func (s *ParserSuite) TestBadLength() {
	stream := "8=FIXT.1.1\x019=111\x0135=D\x0134=4\x0149=TW\x0152=20140511-23:10:34\x0156=ISLD\x0111=ID\x0121=3\x0140=1\x0154=1\x0155=INTC\x0160=20140511-23:10:34\x0110=234\x018=FIXT.1.1\x019=95\x0135=D\x0134=5\x0149=TW\x0152=20140511-23:10:34\x0156=ISLD\x0111=ID\x0121=3\x0140=1\x0154=1\x0155=INTC\x0160=20140511-23:10:34\x0110=198\x01"

	s.reader = strings.NewReader(stream)
	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal("8=FIXT.1.1\x019=95\x0135=D\x0134=5\x0149=TW\x0152=20140511-23:10:34\x0156=ISLD\x0111=ID\x0121=3\x0140=1\x0154=1\x0155=INTC\x0160=20140511-23:10:34\x0110=198\x01", msg.String())
}

func (s *ParserSuite) TestReadEOF() {
	var testCases = []struct {
		stream string
	}{
		{""},
		{"hello8=FIX.4.0"},
	}

	for _, tc := range testCases {
		s.SetupTest()

		s.reader = strings.NewReader(tc.stream)
		msg, err := s.parser.ReadMessage()
		s.Nil(msg)

		s.NotNil(err)
		s.Equal("EOF", err.Error())
	}
}

func (s *ParserSuite) TestReadMessage() {
	stream := "hello8=FIX.4.0\x019=5\x01blah\x0110=103\x018=FIX.4.0\x019=4\x01foo\x0110=103\x01"
	s.reader = strings.NewReader(stream)

	var testCases = []struct {
		expectedBytes string
	}{
		{expectedBytes: "8=FIX.4.0\x019=5\x01blah\x0110=103\x01"},
		{expectedBytes: "8=FIX.4.0\x019=4\x01foo\x0110=103\x01"},
	}

	for _, tc := range testCases {
		msg, err := s.parser.ReadMessage()
		s.Nil(err)

		s.Equal(tc.expectedBytes, msg.String())
	}
}

// TestReadMessageSkipsNoise checks that garbage in front of a frame does not
// prevent the frame from being delivered.
func (s *ParserSuite) TestReadMessageSkipsNoise() {
	stream := "some random log text\n8=FIX.4.2\x019=6\x01AAAAA\x0110=000\x01"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal("8=FIX.4.2\x019=6\x01AAAAA\x0110=000\x01", msg.String())
}

// TestReadMessageSkipsBadVersion checks that frames carrying a BeginString
// that is not part of the supported set are skipped.
func (s *ParserSuite) TestReadMessageSkipsBadVersion() {
	stream := "8=FIX.9.9\x019=5\x01blah\x0110=103\x018=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal("8=FIX.4.2\x019=5\x01blah\x0110=103\x01", msg.String())
}

// TestReadMessageEmbeddedFrame checks that a valid frame hidden inside the
// bytes of a malformed frame is still delivered.
func (s *ParserSuite) TestReadMessageEmbeddedFrame() {
	good := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	stream := "8=FIX.4.2\x019=0000000005\x01" + good + "junk"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(good, msg.String())
}

// TestReadMessageEmbeddedFrameLongHeader checks the same for a malformed frame
// whose declared length is long enough to span the embedded frame.
func (s *ParserSuite) TestReadMessageEmbeddedFrameLongHeader() {
	good := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	stream := "8=FIX.4.2\x019=400\x01" + strings.Repeat("x", 50) + good + strings.Repeat("y", 400)
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(good, msg.String())
}

// TestReadMessageTruncatedChecksum checks that a frame declaring a body length
// whose end is missing the trailing checksum delimiter is skipped.
func (s *ParserSuite) TestReadMessageTruncatedChecksum() {
	good := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	stream := good + "8=FIX.4.2\x019=3\x01abc\x0110=10"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(good, msg.String())

	msg, err = s.parser.ReadMessage()
	s.Nil(msg)
	s.Equal(io.EOF, err)
}

// TestReadMessagePartialTail checks that an incomplete frame at the end of
// the stream is discarded while frames received before it are delivered.
func (s *ParserSuite) TestReadMessagePartialTail() {
	good := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	stream := good + "8=FIX.4.2\x019=500\x01partial"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(good, msg.String())

	msg, err = s.parser.ReadMessage()
	s.Nil(msg)
	s.Equal(io.EOF, err)
}

// TestReadMessageBadChecksumSkipped checks that a frame whose BodyLength lands
// short of a complete checksum field is skipped and any valid frame contained
// in it is still delivered.
func (s *ParserSuite) TestReadMessageBadChecksumSkipped() {
	good := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	stream := "8=FIX.4.2\x019=10\x01xx\x01" + good
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(good, msg.String())
}

// TestReadMessageMalformedChecksumSkipped checks that bytes whose declared
// length lands on "10=" but whose checksum field is not three digits plus a
// delimiter are not accepted, and that a following valid frame is delivered.
func (s *ParserSuite) TestReadMessageMalformedChecksumSkipped() {
	good := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	stream := "8=FIX.4.2\x019=7\x01abc\x0110=1x3\x01" + good
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(good, msg.String())
}

// TestReadMessageSkipsOnlyBadCandidate checks that an earlier malformed header
// does not take priority over a later valid frame that starts within its
// declared span: the valid frame is delivered.
func (s *ParserSuite) TestReadMessageSkipsOnlyBadCandidate() {
	first := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	second := "8=FIX.4.2\x019=6\x01blah2\x0110=103\x01"
	stream := "8=FIX.4.2\x019=400\x01junk" + first + second
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(first, msg.String())

	msg, err = s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(second, msg.String())
}

// TestReadMessageBadChecksumValueAccepted checks that the checksum value itself
// is not validated: the field only has to be three digits.
func (s *ParserSuite) TestReadMessageBadChecksumValueAccepted() {
	stream := "8=FIX.4.0\x019=5\x01blah\x0110=999\x01"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal(stream, msg.String())
}

// TestReadMessageDeliversImmediately checks that a frame is handed over as soon
// as its last byte has arrived, without waiting for a subsequent chunk.
func (s *ParserSuite) TestReadMessageDeliversImmediately() {
	stream := "8=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	rd := &parserImmediateReader{data: []byte(stream)}
	p := newParser(rd)

	type result struct {
		msg string
		err error
	}
	done := make(chan result, 1)
	go func() {
		msg, err := p.ReadMessage()
		if msg == nil {
			done <- result{err: err}
			return
		}
		done <- result{msg: msg.String()}
	}()

	select {
	case r := <-done:
		s.NoError(r.err)
		s.Equal(stream, r.msg)
	case <-time.After(time.Second):
		s.Fail("ReadMessage did not return a complete frame promptly")
	}
}

// TestReadMessageTrailing8Kept checks that boundary bytes are not lost: a
// trailing '8' from one chunk and "=" from the next still form a frame start.
func (s *ParserSuite) TestReadMessageTrailing8Kept() {
	stream := "noise8" + "=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	r := &parserChunkStringReader{data: []byte(stream), chunk: 8}
	p := newParser(r)

	msg, err := p.ReadMessage()
	s.NoError(err)
	s.Equal("8=FIX.4.2\x019=5\x01blah\x0110=103\x01", msg.String())
}

// TestReadMessageDoesNotErrorOnBadBytes checks that malformed input never
// produces an error: the read loop keeps returning frames and only io.EOF ends
// it, which is what readLoop relies on to keep the connection alive.
func (s *ParserSuite) TestReadMessageDoesNotErrorOnBadBytes() {
	stream := "8=FIX.9.9\x019=5\x01abc\x0110=000\x018=FIX.4.2\x019=0\x018=FIX.4.2\x019=5\x01blah\x0110=103\x01"
	s.reader = strings.NewReader(stream)

	msg, err := s.parser.ReadMessage()
	s.NoError(err)
	s.Equal("8=FIX.4.2\x019=5\x01blah\x0110=103\x01", msg.String())

	msg, err = s.parser.ReadMessage()
	s.Nil(msg)
	s.Equal(io.EOF, err)
}

// TestLastReadUpdated checks that every read refreshes lastRead, which the
// connection layer forwards to the session with each message.
func (s *ParserSuite) TestLastReadUpdated() {
	before := time.Now()
	s.reader = strings.NewReader("8=FIX.4.2\x019=5\x01blah\x0110=103\x01")
	_, err := s.parser.ReadMessage()
	s.NoError(err)
	s.False(s.parser.lastRead.Before(before))
}

// parserChunkStringReader delivers exactly chunk bytes per Read.
type parserChunkStringReader struct {
	data  []byte
	pos   int
	chunk int
}

func (r *parserChunkStringReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := r.chunk
	if n > len(p) {
		n = len(p)
	}
	if n > len(r.data)-r.pos {
		n = len(r.data) - r.pos
	}
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}
