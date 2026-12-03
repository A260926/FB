package imapserver

import (
	"fmt"
	"strings"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/internal/imapwire"
)

func (c *Conn) handleThread(dec *imapwire.Decoder, numKind NumKind) error {
	if !dec.ExpectSP() {
		return dec.Err()
	}

	var alg string
	if !dec.ExpectAtom(&alg) {
		return dec.Err()
	}
	if !dec.ExpectSP() {
		return dec.Err()
	}

	var charset string
	if !dec.ExpectAString(&charset) {
		return dec.Err()
	}
	switch strings.ToUpper(charset) {
	case "US-ASCII", "UTF-8":
		// nothing to do
	default:
		return &imap.Error{
			Type: imap.StatusResponseTypeNo,
			Code: imap.ResponseCodeBadCharset,
			Text: "Only US-ASCII and UTF-8 are supported THREAD charsets",
		}
	}

	// Only REFERENCES is supported. ORDEREDSUBJECT and unknown algorithms are
	// protocol errors.
	threadAlg := imap.ThreadAlgorithm(strings.ToUpper(alg))
	if threadAlg != imap.ThreadReferences {
		return &imap.Error{
			Type: imap.StatusResponseTypeBad,
			Code: imap.ResponseCodeClientBug,
			Text: fmt.Sprintf("Unsupported THREAD algorithm %q", alg),
		}
	}

	if !dec.ExpectSP() {
		return dec.Err()
	}

	var criteria imap.SearchCriteria
	var atom string
	maybeReadSearchKeyAtom(dec, &atom)
	for {
		var err error
		if atom != "" {
			err = readSearchKeyWithAtom(&criteria, dec, atom)
			atom = ""
		} else {
			err = readSearchKey(&criteria, dec)
		}
		if err != nil {
			return fmt.Errorf("in thread search-key: %w", err)
		}
		if !dec.SP() {
			break
		}
	}

	if !dec.ExpectCRLF() {
		return dec.Err()
	}

	if err := c.checkState(imap.ConnStateSelected); err != nil {
		return err
	}

	session, ok := c.session.(SessionThread)
	if !ok || !c.server.options.caps().Has(imap.CapThreadReferences) {
		return newClientBugError("THREAD is not supported")
	}

	w := &ThreadWriter{conn: c}
	options := &imap.ThreadOptions{Algorithm: threadAlg}
	return session.Thread(w, numKind, &criteria, options)
}

// ThreadData is a thread returned by the THREAD command.
//
// Chain contains the message numbers of successive parent and child messages.
// SubThreads contains nested sibling threads.
type ThreadData struct {
	Chain      []uint32
	SubThreads []ThreadData
}

// ThreadWriter writes THREAD responses.
type ThreadWriter struct {
	conn *Conn
}

// WriteThread writes the complete THREAD response for the provided list of
// top-level threads. An empty or nil list results in an empty THREAD response.
func (w *ThreadWriter) WriteThread(threads []ThreadData) error {
	enc := newResponseEncoder(w.conn)
	defer enc.end()

	enc.Atom("*").SP().Atom("THREAD")
	for i := range threads {
		enc.SP()
		writeThreadData(enc.Encoder, &threads[i])
	}
	return enc.CRLF()
}

func writeThreadData(enc *imapwire.Encoder, data *ThreadData) {
	enc.Special('(')
	first := true
	for _, num := range data.Chain {
		if !first {
			enc.SP()
		}
		first = false
		enc.Number(num)
	}
	for i := range data.SubThreads {
		if !first {
			enc.SP()
		}
		first = false
		writeThreadData(enc, &data.SubThreads[i])
	}
	enc.Special(')')
}
