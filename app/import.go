// Package app is the message-import service's backend adapter.
package app

import (
	"bytes"
	"errors"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapserver"
)

type Message struct {
	Body  []byte
	Flags []imap.Flag
	Time  time.Time
}

type literal struct {
	*bytes.Reader
	size int64
}

func (r literal) Size() int64     { return r.size }
func bodyReader(b []byte) literal { return literal{bytes.NewReader(b), int64(len(b))} }

// ImportOne is the existing single-message import path.
func ImportOne(s imapserver.Session, mailbox string, m Message) (*imap.AppendData, error) {
	return s.Append(mailbox, bodyReader(m.Body), &imap.AppendOptions{Flags: m.Flags, Time: m.Time})
}

var ErrBatchUnavailable = errors.New("atomic message import unavailable")
