package memory

import (
	"io/ioutil"
	"time"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/backend"
	"github.com/emersion/go-imap/backend/backendutil"
)

var Delimiter = "/"

type Mailbox struct {
	Subscribed bool
	Messages   []*Message

	name    string
	user    *User
	nextUID uint32
}

func (mbox *Mailbox) Name() string {
	return mbox.name
}

func (mbox *Mailbox) Info() (*imap.MailboxInfo, error) {
	info := &imap.MailboxInfo{
		Delimiter: Delimiter,
		Name:      mbox.name,
	}
	return info, nil
}

// uidNextLocked returns the UID that will be assigned to the next appended
// message. It is monotonic: once allocated, deletions do not move it
// backwards. Caller holds Backend.mu.
func (mbox *Mailbox) uidNextLocked() uint32 {
	if mbox.nextUID > 0 {
		return mbox.nextUID
	}
	var uid uint32
	for _, msg := range mbox.Messages {
		if msg.Uid > uid {
			uid = msg.Uid
		}
	}
	return uid + 1
}

// allocUIDLocked assigns and advances the next UID. Caller holds Backend.mu.
func (mbox *Mailbox) allocUIDLocked() uint32 {
	uid := mbox.uidNextLocked()
	mbox.nextUID = uid + 1
	return uid
}

func hasFlag(flags []string, wanted string) bool {
	for _, flag := range flags {
		if flag == wanted {
			return true
		}
	}
	return false
}

func (mbox *Mailbox) flagsLocked() []string {
	flagsMap := make(map[string]bool)
	for _, msg := range mbox.Messages {
		for _, f := range msg.Flags {
			if !flagsMap[f] {
				flagsMap[f] = true
			}
		}
	}

	var flags []string
	for f := range flagsMap {
		flags = append(flags, f)
	}
	return flags
}

func (mbox *Mailbox) unseenSeqNumLocked() uint32 {
	for i, msg := range mbox.Messages {
		if !hasFlag(msg.Flags, imap.SeenFlag) {
			return uint32(i + 1)
		}
	}
	return 0
}

func (mbox *Mailbox) unseenCountLocked() uint32 {
	var unseen uint32
	for _, msg := range mbox.Messages {
		if !hasFlag(msg.Flags, imap.SeenFlag) {
			unseen++
		}
	}
	return unseen
}

// notifyUpdateLocked builds a snapshot update for the current mailbox state.
// Caller holds Backend.mu.
func (mbox *Mailbox) notifyUpdateLocked(kind backend.NotifyUpdateKind, seqNum uint32, msg *Message, uidRequested bool) *backend.NotifyUpdate {
	var uid uint32
	var flags []string
	if msg != nil {
		uid = msg.Uid
		flags = append([]string(nil), msg.Flags...)
	}

	return &backend.NotifyUpdate{
		Update:       backend.NewUpdate(mbox.user.username, mbox.name),
		Kind:         kind,
		SeqNum:       seqNum,
		UID:          uid,
		Flags:        flags,
		Messages:     uint32(len(mbox.Messages)),
		UIDNext:      mbox.uidNextLocked(),
		UIDValidity:  1,
		Unseen:       mbox.unseenCountLocked(),
		UIDRequested: uidRequested,
	}
}

func (mbox *Mailbox) Status(items []imap.StatusItem) (*imap.MailboxStatus, error) {
	mbox.user.be.mu.RLock()
	defer mbox.user.be.mu.RUnlock()

	status := imap.NewMailboxStatus(mbox.name, items)
	status.Flags = mbox.flagsLocked()
	status.PermanentFlags = []string{"\\*"}
	status.UnseenSeqNum = mbox.unseenSeqNumLocked()

	for _, name := range items {
		switch name {
		case imap.StatusMessages:
			status.Messages = uint32(len(mbox.Messages))
		case imap.StatusUidNext:
			status.UidNext = mbox.uidNextLocked()
		case imap.StatusUidValidity:
			status.UidValidity = 1
		case imap.StatusRecent:
			status.Recent = 0 // TODO
		case imap.StatusUnseen:
			status.Unseen = mbox.unseenCountLocked()
		}
	}

	return status, nil
}

func (mbox *Mailbox) SetSubscribed(subscribed bool) error {
	mbox.user.be.mu.Lock()
	defer mbox.user.be.mu.Unlock()
	mbox.Subscribed = subscribed
	return nil
}

func (mbox *Mailbox) Check() error {
	return nil
}

func (mbox *Mailbox) ListMessages(uid bool, seqSet *imap.SeqSet, items []imap.FetchItem, ch chan<- *imap.Message) error {
	defer close(ch)

	mbox.user.be.mu.RLock()
	defer mbox.user.be.mu.RUnlock()

	for i, msg := range mbox.Messages {
		seqNum := uint32(i + 1)

		var id uint32
		if uid {
			id = msg.Uid
		} else {
			id = seqNum
		}
		if !seqSet.Contains(id) {
			continue
		}

		m, err := msg.Fetch(seqNum, items)
		if err != nil {
			continue
		}

		ch <- m
	}

	return nil
}

func (mbox *Mailbox) SearchMessages(uid bool, criteria *imap.SearchCriteria) ([]uint32, error) {
	mbox.user.be.mu.RLock()
	defer mbox.user.be.mu.RUnlock()

	var ids []uint32
	for i, msg := range mbox.Messages {
		seqNum := uint32(i + 1)

		ok, err := msg.Match(seqNum, criteria)
		if err != nil || !ok {
			continue
		}

		var id uint32
		if uid {
			id = msg.Uid
		} else {
			id = seqNum
		}
		ids = append(ids, id)
	}
	return ids, nil
}

func (mbox *Mailbox) CreateMessage(flags []string, date time.Time, body imap.Literal) error {
	b, err := ioutil.ReadAll(body)
	if err != nil {
		return err
	}
	if date.IsZero() {
		date = time.Now()
	}

	mbox.user.be.mu.Lock()
	msg := &Message{
		Uid:   mbox.allocUIDLocked(),
		Date:  date,
		Size:  uint32(len(b)),
		Flags: append([]string(nil), flags...),
		Body:  b,
	}
	mbox.Messages = append(mbox.Messages, msg)
	update := mbox.notifyUpdateLocked(backend.NotifyMessageNew, uint32(len(mbox.Messages)), msg, false)
	mbox.user.be.mu.Unlock()

	// Emit outside the state lock: delivery waits for network writes to finish.
	mbox.user.be.emit(update)
	return nil
}

func (mbox *Mailbox) UpdateMessagesFlags(uid bool, seqset *imap.SeqSet, op imap.FlagsOp, flags []string) error {
	mbox.user.be.mu.Lock()
	var updates []*backend.NotifyUpdate
	for i, msg := range mbox.Messages {
		var id uint32
		if uid {
			id = msg.Uid
		} else {
			id = uint32(i + 1)
		}
		if !seqset.Contains(id) {
			continue
		}

		msg.Flags = backendutil.UpdateFlags(msg.Flags, op, flags)
		updates = append(updates, mbox.notifyUpdateLocked(backend.NotifyFlagsChanged, uint32(i+1), msg, uid))
	}
	mbox.user.be.mu.Unlock()

	for _, update := range updates {
		mbox.user.be.emit(update)
	}
	return nil
}

func (mbox *Mailbox) CopyMessages(uid bool, seqset *imap.SeqSet, destName string) error {
	mbox.user.be.mu.Lock()
	dest, ok := mbox.user.mailboxes[destName]
	if !ok {
		mbox.user.be.mu.Unlock()
		return backend.ErrNoSuchMailbox
	}

	var updates []*backend.NotifyUpdate
	for i, msg := range mbox.Messages {
		var id uint32
		if uid {
			id = msg.Uid
		} else {
			id = uint32(i + 1)
		}
		if !seqset.Contains(id) {
			continue
		}

		msgCopy := *msg
		msgCopy.Flags = append([]string(nil), msg.Flags...)
		msgCopy.Uid = dest.allocUIDLocked()
		dest.Messages = append(dest.Messages, &msgCopy)

		// The change happens in the destination mailbox.
		updates = append(updates, dest.notifyUpdateLocked(backend.NotifyMessageNew, uint32(len(dest.Messages)), &msgCopy, false))
	}
	mbox.user.be.mu.Unlock()

	for _, update := range updates {
		mbox.user.be.emit(update)
	}
	return nil
}

func (mbox *Mailbox) Expunge() error {
	mbox.user.be.mu.Lock()
	var updates []*backend.NotifyUpdate

	// Iterate backwards so removing higher indices keeps lower sequence
	// numbers stable; each event carries the sequence number the message had
	// at the moment it was removed.
	for i := len(mbox.Messages) - 1; i >= 0; i-- {
		msg := mbox.Messages[i]
		if !hasFlag(msg.Flags, imap.DeletedFlag) {
			continue
		}

		seqNum := uint32(i + 1)
		mbox.Messages = append(mbox.Messages[:i], mbox.Messages[i+1:]...)

		update := mbox.notifyUpdateLocked(backend.NotifyMessageExpunged, seqNum, msg, false)
		updates = append(updates, update)
	}
	mbox.user.be.mu.Unlock()

	for _, update := range updates {
		mbox.user.be.emit(update)
	}
	return nil
}
