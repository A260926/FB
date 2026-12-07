package imapserver

import "github.com/emersion/go-imap/v2"

// MultiAppendData describes the successful commit of an ordered message batch.
// This file declares the application contract; it contains no implementation.
type MultiAppendData struct {
	UIDValidity uint32
	UIDs        imap.UIDSet
}

// AppendTransaction owns messages staged for one APPEND command.
// Append consumes the entire reader before returning success and retains its
// own copy of options. It must not publish messages, UIDs, or mailbox updates.
// Commit publishes the complete group atomically or leaves the mailbox intact.
// Abort is idempotent and discards an uncommitted group. Calls are sequential.
type AppendTransaction interface {
	Append(imap.LiteralReader, *imap.AppendOptions) error
	Commit() (*MultiAppendData, error)
	Abort() error
}

// SessionMultiAppend is optional. Existing Session implementations remain valid.
type SessionMultiAppend interface {
	Session
	BeginAppend(mailbox string) (AppendTransaction, error)
}
