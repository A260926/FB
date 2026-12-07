// Copyright (c) 2025 Shivaram Lingamneni
// released under the MIT license

package history

import (
	"errors"
	"io"
	"time"
)

var (
	ErrDisallowed = errors.New("disallowed")
	ErrNotFound   = errors.New("not found")

	// ErrRevisionMismatch is returned by atomic message edits when the caller's
	// expected revision does not match the record's current revision. The current
	// revision is returned alongside the error.
	ErrRevisionMismatch = errors.New("revision mismatch")

	// ErrUnsupportedStorage is returned when a persistent history backend does
	// not implement message editing (e.g., MySQL or PostgreSQL in this build).
	ErrUnsupportedStorage = errors.New("message editing is not supported by this storage backend")
)

// EditResult describes the outcome of a successful atomic message edit.
type EditResult struct {
	// Item is the updated history item (body, revision and edit timestamp updated;
	// msgid, original time, author, account, position and original tags preserved).
	Item Item
	// Revision is the new (post-edit) revision number.
	Revision int
	// EditedAt is the timestamp recorded for this edit.
	EditedAt time.Time
}

// Editor is implemented by history backends that support atomic in-place message
// editing with optimistic revision concurrency control.
type Editor interface {
	// EditMessage atomically replaces the body of the ordinary single-line
	// PRIVMSG identified by msgid. accountName is the uncasefolded account name
	// of the requesting session ("*" for anonymous sessions); the edit is only
	// allowed when it matches the sender's account. expectedRevision is the
	// revision the caller believes the message currently has (the original
	// message is revision 0). On success it returns the updated result and the
	// new revision. On a revision conflict it returns ErrRevisionMismatch and
	// the current revision. ErrNotFound means the msgid is absent or is not an
	// editable channel PRIVMSG (redacted, expired or evicted); ErrDisallowed
	// means the requester is not the sender. Any other error is a storage failure.
	EditMessage(msgid, accountName string, expectedRevision int, newText string, editedAt time.Time) (result EditResult, currentRevision int, err error)
}

// Database is an interface for persistent history storage backends.
type Database interface {
	// Close closes the database connection and releases resources.
	io.Closer

	// AddChannelItem adds a history item for a channel.
	// target is the casefolded channel name.
	// account is the sender's casefolded account name ("" for no account).
	AddChannelItem(target string, item Item, account string) error

	// AddDirectMessage adds a history item for a direct message.
	// All identifiers are casefolded; account identifiers are "" for no account.
	AddDirectMessage(sender, senderAccount, recipient, recipientAccount string, item Item) error

	// LoadMsgid loads a message by its msgid. It returns the deserialized
	// message and the name of the associated channel (if any),
	// in an undefined state of case normalization.
	LoadMsgid(msgid string) (channel string, item Item, err error)

	// DeleteMsgid deletes a message by its msgid.
	DeleteMsgid(msgid string) error

	// MakeSequence creates a Sequence for querying history.
	// target is the primary target (channel or account), casefolded.
	// correspondent is the casefolded DM correspondent (empty for channels).
	// cutoff is the earliest time to include in results.
	MakeSequence(target, correspondent string, cutoff time.Time) Sequence

	// ListChannels returns the timestamp of the latest message in each
	// of the given channels (specified as casefolded names).
	ListChannels(cfchannels []string) (results []TargetListing, err error)

	// ListCorrespondents lists the DM correspondents associated with an account,
	// in order to implement CHATHISTORY TARGETS.
	ListCorrespondents(cftarget string, start, end time.Time, limit int) ([]TargetListing, error)

	// these are for theoretical GDPR compliance, not actual chat functionality,
	// and are not essential:

	// Forget enqueues an account (casefolded) for message deletion.
	// This is used for GDPR-style "right to be forgotten" requests.
	// The actual deletion happens asynchronously.
	Forget(account string)

	// Export exports all messages for an account (casefolded) to the given writer.
	Export(account string, writer io.Writer)
}

type noopDatabase struct{}

// NewNoopDatabase returns a Database implementation that does nothing.
func NewNoopDatabase() Database {
	return noopDatabase{}
}

func (n noopDatabase) Close() error {
	return nil
}

func (n noopDatabase) AddChannelItem(target string, item Item, account string) error {
	return nil
}

func (n noopDatabase) AddDirectMessage(sender, senderAccount, recipient, recipientAccount string, item Item) error {
	return nil
}

func (n noopDatabase) LoadMsgid(msgid string) (target string, item Item, err error) {
	err = ErrNotFound
	return
}

func (n noopDatabase) DeleteMsgid(msgid string) error {
	return ErrNotFound
}

func (n noopDatabase) Forget(account string) {
	// no-op
}

func (n noopDatabase) Export(account string, writer io.Writer) {
	// no-op
}

func (n noopDatabase) ListChannels(cfchannels []string) (results []TargetListing, err error) {
	return nil, nil
}

func (n noopDatabase) ListCorrespondents(target string, start, end time.Time, limit int) (results []TargetListing, err error) {
	return nil, nil
}

func (n noopDatabase) MakeSequence(target, correspondent string, cutoff time.Time) Sequence {
	return noopSequence{}
}

// noopSequence is a no-op implementation of Sequence.
// XXX: this should never be accessed, because if persistent history is disabled,
// we should always be working with a bufferSequence instead. But we might as well
// be defensive in case there's an edge case where (noopDatabase).MakeSequence ends
// up getting called.
type noopSequence struct{}

func (n noopSequence) Between(start, end Selector, limit int) (results []Item, err error) {
	return nil, nil
}

func (n noopSequence) Around(start Selector, limit int) (results []Item, err error) {
	return nil, nil
}

func (n noopSequence) Cutoff() time.Time {
	return time.Time{}
}

func (n noopSequence) Ephemeral() bool {
	return false // we're pretending to be an empty database
}
