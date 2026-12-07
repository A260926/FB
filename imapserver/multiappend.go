package imapserver

import (
	"fmt"
	"io"
	"strings"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/internal"
	"github.com/emersion/go-imap/v2/internal/imapwire"
)

// errMultiAppendCancelled is returned when a MULTIAPPEND batch is cancelled by
// a zero-length literal.
var errMultiAppendCancelled = &imap.Error{
	Type: imap.StatusResponseTypeNo,
	Text: "MULTIAPPEND cancelled by a zero-length literal",
}

// multiAppendEnabled reports whether the MULTIAPPEND extension is advertised
// on the current connection: the capability must be opted in through Options,
// the session must implement the optional transactional interface, and the
// connection must be authenticated.
func (c *Conn) multiAppendEnabled() bool {
	if c.state != imap.ConnStateAuthenticated && c.state != imap.ConnStateSelected {
		return false
	}
	if !c.server.options.caps().Has(imap.CapMultiAppend) {
		return false
	}
	_, ok := c.session.(SessionMultiAppend)
	return ok
}

// handleMultiAppend implements RFC 3502's multi-message APPEND.
//
// Messages are staged through an AppendTransaction and only become visible when
// the whole command has been received and Commit succeeds. Once a failure has
// been observed, the remaining declared non-synchronizing literals and their
// metadata are drained up to the actual command end; synchronizing literal
// headers remain rejection boundaries, so no further continuation requests are
// sent.
func (c *Conn) handleMultiAppend(tag string, dec *imapwire.Decoder) error {
	var mailbox string
	if !dec.ExpectSP() || !dec.ExpectMailbox(&mailbox) || !dec.ExpectSP() {
		return dec.Err()
	}

	if err := c.checkState(imap.ConnStateAuthenticated); err != nil {
		return err
	}

	sess, ok := c.session.(SessionMultiAppend)
	if !ok {
		return newClientBugError("MULTIAPPEND is not supported by this session")
	}

	appendLimit := int64(defaultAppendLimit)
	if appendLimitSession, ok := c.session.(SessionAppendLimit); ok {
		appendLimit = int64(appendLimitSession.AppendLimit())
	}

	tx, beginErr := sess.BeginAppend(mailbox)
	txOpen := beginErr == nil
	abortTx := func() {
		if txOpen {
			_ = tx.Abort()
			txOpen = false
		}
	}
	defer abortTx()

	c.setReadTimeout(literalReadTimeout)
	defer c.setReadTimeout(cmdReadTimeout)

	var (
		failed  bool
		failErr error
	)
	if beginErr != nil {
		// The command frames still have to be parsed and drained so the next
		// command stays aligned; the transaction itself is unavailable.
		failed = true
		failErr = beginErr
	}

	setFailure := func(err error) {
		if !failed {
			failed = true
			failErr = err
		}
	}

	for first := true; ; first = false {
		if !first {
			// Another message is introduced by SP; otherwise the command ends
			// with CRLF.
			if !dec.Special(' ') {
				if !dec.ExpectCRLF() {
					return dec.Err()
				}
				break
			}
		}

		options, dataExt, err := parseAppendMessageMeta(dec)
		if err != nil {
			// The frame length cannot be determined: surface the protocol
			// error; the deferred abort discards any staged messages.
			if failed {
				return failErr
			}
			return err
		}

		lit, nonSync, ok := dec.LiteralReader()
		if !ok {
			dec.Expect(false, "literal")
			if failed {
				return failErr
			}
			return dec.Err()
		}
		size := lit.Size()

		// A zero-length literal cancels the whole batch, even after complete
		// messages. No continuation request is sent. A synchronizing zero
		// literal is the command boundary: the client is waiting for a
		// response. A non-synchronizing one may be followed by more pipelined
		// frames, which are drained up to the real command end.
		if size == 0 {
			if _, err := io.Copy(io.Discard, lit); err != nil {
				if failed {
					return failErr
				}
				return err
			}
			dec.MarkLineEnd()
			setFailure(errMultiAppendCancelled)
			if !nonSync {
				return failErr
			}
			continue
		}

		if !failed {
			if size > appendLimit {
				err := &imap.Error{
					Type: imap.StatusResponseTypeNo,
					Code: imap.ResponseCodeTooBig,
					Text: fmt.Sprintf("Literals are limited to %v bytes for this command", appendLimit),
				}
				if !nonSync {
					// The payload has not been sent yet: reject without waiting.
					dec.MarkLineEnd()
					return err
				}
				setFailure(err)
			} else if err := c.acceptLiteral(size, nonSync); err != nil {
				if !nonSync {
					dec.MarkLineEnd()
					return err
				}
				setFailure(err)
			}
		} else {
			// After a failure no new continuation requests are allowed: a
			// synchronizing header is a rejection boundary.
			if !nonSync {
				dec.MarkLineEnd()
				return failErr
			}
		}

		if !failed && tx != nil {
			if err := tx.Append(lit, options); err != nil {
				setFailure(err)
			}
		}

		// An admitted literal always has its declared number of bytes on the
		// wire; consume the remainder even when staging failed.
		if _, err := io.Copy(io.Discard, lit); err != nil {
			if failed {
				return failErr
			}
			return err
		}

		if dataExt != "" && !dec.ExpectSpecial(')') {
			if failed {
				return failErr
			}
			return dec.Err()
		}
	}

	if failed {
		return failErr
	}

	committed, err := tx.Commit()
	if err != nil {
		return err
	}
	txOpen = false

	if err := c.poll("APPEND"); err != nil {
		return err
	}
	return c.writeMultiAppendOK(tag, committed)
}

// parseAppendMessageMeta parses the optional flag list, date-time and UTF8
// wrapper preceding one message literal in an APPEND command.
func parseAppendMessageMeta(dec *imapwire.Decoder) (*imap.AppendOptions, string, error) {
	var options imap.AppendOptions

	hasFlagList, err := dec.List(func() error {
		flag, err := internal.ExpectFlag(dec)
		if err != nil {
			return err
		}
		options.Flags = append(options.Flags, flag)
		return nil
	})
	if err != nil {
		return nil, "", err
	}
	if hasFlagList && !dec.ExpectSP() {
		return nil, "", dec.Err()
	}

	t, err := internal.DecodeDateTime(dec)
	if err != nil {
		return nil, "", err
	}
	if !t.IsZero() && !dec.ExpectSP() {
		return nil, "", dec.Err()
	}
	options.Time = t

	var dataExt string
	if !dec.Special('~') && dec.Atom(&dataExt) {
		switch strings.ToUpper(dataExt) {
		case "UTF8":
			// '~' is the literal8 prefix
			if !dec.ExpectSP() || !dec.ExpectSpecial('(') || !dec.ExpectSpecial('~') {
				return nil, "", dec.Err()
			}
		default:
			return nil, "", newClientBugError("Unknown APPEND data extension")
		}
	}

	return &options, dataExt, nil
}

func (c *Conn) writeMultiAppendOK(tag string, data *MultiAppendData) error {
	enc := newResponseEncoder(c)
	defer enc.end()

	enc.Atom(tag).SP().Atom("OK").SP()
	if data != nil && len(data.UIDs) > 0 {
		enc.Special('[')
		enc.Atom("APPENDUID").SP().Number(data.UIDValidity).SP().NumSet(data.UIDs)
		enc.Special(']').SP()
	}
	enc.Text("APPEND completed")
	return enc.CRLF()
}
