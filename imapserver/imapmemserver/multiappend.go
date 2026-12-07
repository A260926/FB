package imapmemserver

import (
	"bytes"
	"errors"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapserver"
)

var errAppendTransactionClosed = errors.New("imapmemserver: append transaction is closed")

// beginAppend creates a transaction staging messages for the mailbox.
//
// The mailbox lock is never held while messages are received: staged messages
// live only in the transaction and become visible to other sessions solely
// through Commit, which assigns UIDs and queues a single EXISTS update.
func (mbox *Mailbox) beginAppend() *appendTransaction {
	return &appendTransaction{mbox: mbox}
}

type appendTransaction struct {
	mbox     *Mailbox
	messages []*message
	closed   bool
}

var _ imapserver.AppendTransaction = (*appendTransaction)(nil)

// Append consumes the whole literal and retains independent copies of the
// payload and of the option data. It never publishes messages, UIDs or mailbox
// updates.
func (tx *appendTransaction) Append(r imap.LiteralReader, options *imap.AppendOptions) error {
	if tx.closed {
		return errAppendTransactionClosed
	}

	var buf bytes.Buffer
	if _, err := buf.ReadFrom(r); err != nil {
		return err
	}

	msg := &message{
		flags: make(map[imap.Flag]struct{}),
		buf:   buf.Bytes(),
	}
	if options.Time.IsZero() {
		msg.t = time.Now()
	} else {
		msg.t = options.Time
	}
	for _, flag := range options.Flags {
		msg.flags[canonicalFlag(flag)] = struct{}{}
	}

	tx.messages = append(tx.messages, msg)
	return nil
}

// Commit publishes the whole staged group atomically. Increasing UIDs are
// assigned in input order and the tracker receives a single final message
// count. Concurrent single-message appends may have committed meanwhile; their
// UIDs are independent.
func (tx *appendTransaction) Commit() (*imapserver.MultiAppendData, error) {
	if tx.closed {
		return nil, errAppendTransactionClosed
	}
	tx.closed = true

	data := &imapserver.MultiAppendData{
		UIDValidity: tx.mbox.uidValidity,
		UIDs:        imap.UIDSetNum(),
	}
	if len(tx.messages) == 0 {
		return data, nil
	}

	tx.mbox.mutex.Lock()
	defer tx.mbox.mutex.Unlock()

	for _, msg := range tx.messages {
		msg.uid = tx.mbox.uidNext
		tx.mbox.uidNext++
		data.UIDs.AddNum(msg.uid)
	}
	tx.mbox.l = append(tx.mbox.l, tx.messages...)
	tx.mbox.tracker.QueueNumMessages(uint32(len(tx.mbox.l)))

	return data, nil
}

// Abort discards the uncommitted group. It is idempotent and leaves UIDNEXT,
// the message list and the tracker untouched.
func (tx *appendTransaction) Abort() error {
	tx.closed = true
	tx.messages = nil
	return nil
}
