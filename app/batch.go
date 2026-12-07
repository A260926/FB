package app

import (
	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapserver"
)

// ImportBatch is the production consumer of the optional backend contract.
// The seed has no backend implementation of that contract yet.
func ImportBatch(s imapserver.Session, mailbox string, messages []Message) (*imapserver.MultiAppendData, error) {
	b, ok := s.(imapserver.SessionMultiAppend)
	if !ok {
		return nil, ErrBatchUnavailable
	}
	tx, err := b.BeginAppend(mailbox)
	if err != nil {
		return nil, err
	}
	committed := false
	defer func() {
		if !committed {
			_ = tx.Abort()
		}
	}()
	for _, m := range messages {
		if err := tx.Append(bodyReader(m.Body), &imap.AppendOptions{Flags: m.Flags, Time: m.Time}); err != nil {
			return nil, err
		}
	}
	data, err := tx.Commit()
	if err != nil {
		return nil, err
	}
	committed = true
	return data, nil
}
