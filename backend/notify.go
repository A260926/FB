package backend

// NotifyUpdateKind identifies the kind of a NotifyUpdate.
//
// This is the small subset of RFC 5465 events implemented by go-imap:
// MessageNew (which covers MessageAppend), MessageExpunge and FlagChange.
type NotifyUpdateKind int

const (
	// NotifyMessageNew is emitted when a message is appended or copied into a
	// mailbox.
	NotifyMessageNew NotifyUpdateKind = iota
	// NotifyMessageExpunged is emitted when one message is permanently removed
	// from a mailbox. SeqNum is the message sequence number at the time of
	// removal.
	NotifyMessageExpunged
	// NotifyFlagsChanged is emitted when a message's flags are updated.
	NotifyFlagsChanged
)

// NotifyUpdate is a single mailbox/message change pushed through the Updates
// channel by a backend that implements the NOTIFY subset.
//
// All fields carry snapshots taken while the backend state lock is held: the
// server may project the same update to several connections with different
// FETCH/STATUS items without sharing mutable message state.
type NotifyUpdate struct {
	Update

	// Kind is the event kind.
	Kind NotifyUpdateKind

	// SeqNum is the message sequence number relevant to the event: the new
	// message's sequence number for NotifyMessageNew, the removed message's
	// current sequence number for NotifyMessageExpunged and the message's
	// sequence number for NotifyFlagsChanged.
	SeqNum uint32
	// UID is the affected message's unique identifier.
	UID uint32
	// Flags is a snapshot copy of the message flags after the change (for
	// NotifyMessageNew and NotifyFlagsChanged).
	Flags []string

	// Messages is the mailbox message count after the change.
	Messages uint32
	// UIDNext is the mailbox's next UID after the change.
	UIDNext uint32
	// UIDValidity is the mailbox UID validity value.
	UIDValidity uint32
	// Unseen is the number of messages without the \Seen flag after the
	// change.
	Unseen uint32

	// UIDRequested is true when the mutating command addressed messages by
	// UID (e.g. UID STORE). It only shapes the classic (non-NOTIFY) FETCH
	// projection to preserve the historical item ordering; NOTIFY FlagChange
	// projections always include UID and FLAGS.
	UIDRequested bool
}

// Compile-time check that NotifyUpdate is an Update.
var _ Update = (*NotifyUpdate)(nil)
