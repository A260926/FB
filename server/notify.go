package server

import (
	"errors"
	"sync"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/backend"
	"github.com/emersion/go-imap/commands"
	"github.com/emersion/go-imap/responses"
)

// notifyKind is the normalized event kind used by the dispatcher and the
// SET-time catch-up replay.
type notifyKind int

const (
	notifyNew notifyKind = iota
	notifyExpunged
	notifyFlags
)

// notifyChange is an immutable snapshot of one backend NotifyUpdate. Every
// connection projection is built from its own copy, so a later flag mutation
// cannot pollute an already queued event and connections never share a
// consumed response channel.
type notifyChange struct {
	seqGlobal uint64

	kind    notifyKind
	mailbox string

	seq   uint32
	uid   uint32
	flags []string

	messages    uint32
	uidNext     uint32
	uidValidity uint32
	unseen      uint32

	// uidRequested records whether the mutating command used UID sequence
	// numbers; it only shapes the legacy (non-NOTIFY) FETCH projection.
	uidRequested bool
}

func notifyChangeFromUpdate(update *backend.NotifyUpdate) *notifyChange {
	kind := notifyNew
	switch update.Kind {
	case backend.NotifyMessageExpunged:
		kind = notifyExpunged
	case backend.NotifyFlagsChanged:
		kind = notifyFlags
	}
	return &notifyChange{
		kind:         kind,
		mailbox:      update.Mailbox(),
		seq:          update.SeqNum,
		uid:          update.UID,
		flags:        append([]string(nil), update.Flags...),
		messages:     update.Messages,
		uidNext:      update.UIDNext,
		uidValidity:  update.UIDValidity,
		unseen:       update.Unseen,
		uidRequested: update.UIDRequested,
	}
}

// snapshotMessage builds a per-connection FETCH message projection from the
// event snapshot. The flags slice is copied again for the projected message.
func (ch *notifyChange) snapshotMessage(items []imap.FetchItem) *imap.Message {
	msg := imap.NewMessage(ch.seq, items)
	for _, item := range items {
		switch item {
		case imap.FetchUid:
			msg.Uid = ch.uid
		case imap.FetchFlags:
			msg.Flags = append([]string(nil), ch.flags...)
		}
	}
	return msg
}

func oneShotFetchResponse(msg *imap.Message) *responses.Fetch {
	messages := make(chan *imap.Message, 1)
	messages <- msg
	close(messages)
	return &responses.Fetch{Messages: messages}
}

func oneShotExpungeResponse(seqNum uint32) *responses.Expunge {
	seqNums := make(chan uint32, 1)
	seqNums <- seqNum
	close(seqNums)
	return &responses.Expunge{SeqNums: seqNums}
}

// notifyEvents is the normalized event set of one NOTIFY group.
type notifyEvents struct {
	new      bool
	expunged bool
	flags    bool
	newItems []imap.FetchItem
}

func notifyEventsFromGroup(group *commands.NotifyGroup) notifyEvents {
	events := notifyEvents{
		newItems: append([]imap.FetchItem(nil), group.NewFetchItems...),
	}
	for _, event := range group.Events {
		switch event {
		case commands.NotifyEventMessageNew:
			events.new = true
		case commands.NotifyEventMessageExpunge:
			events.expunged = true
		case commands.NotifyEventFlagChange:
			events.flags = true
		}
	}
	return events
}

// notifySelectedPref is the SELECTED group projection.
type notifySelectedPref struct {
	events notifyEvents
}

// notifyMailboxPref is the MAILBOXES group projection for one exact name.
type notifyMailboxPref struct {
	events notifyEvents
}

// notifyPrefs is the immutable-per-installation NOTIFY subscription of one
// connection. A non-nil value is installed by both NOTIFY SET and NOTIFY NONE;
// an empty subscription means NONE and suppresses all pushes.
type notifyPrefs struct {
	selected *notifySelectedPref

	// mailboxes maps an exact registered mailbox name to its projection.
	mailboxes map[string]notifyMailboxPref
	// mailboxOrder preserves the order of first occurrence in the command,
	// used for the initial STATUS responses.
	mailboxOrder []string
	// mailboxEvents is the shared event set of the single MAILBOXES group.
	mailboxEvents notifyEvents
}

func buildNotifyPrefs(cmd *commands.Notify, user backend.User) *notifyPrefs {
	prefs := &notifyPrefs{mailboxes: make(map[string]notifyMailboxPref)}

	for _, group := range cmd.Groups {
		switch group.Selector {
		case commands.NotifySelectorSelected:
			if group.None {
				// Explicit SELECTED NONE: no selected projection.
				prefs.selected = nil
				continue
			}
			prefs.selected = &notifySelectedPref{events: notifyEventsFromGroup(group)}

		case commands.NotifySelectorMailboxes:
			if group.None {
				continue
			}
			events := notifyEventsFromGroup(group)
			prefs.mailboxEvents = events
			for _, name := range group.Mailboxes {
				// Names that do not exist at registration time are ignored.
				// '*' and '%' are exact characters here: GetMailbox performs a
				// plain map lookup, no wildcard expansion.
				if _, err := user.GetMailbox(name); err != nil {
					continue
				}
				if _, exists := prefs.mailboxes[name]; !exists {
					prefs.mailboxOrder = append(prefs.mailboxOrder, name)
				}
				prefs.mailboxes[name] = notifyMailboxPref{events: events}
			}
		}
	}

	return prefs
}

// notifyLog keeps a bounded per-mailbox ring of recent normalized changes so
// that a NOTIFY SET can replay changes accumulated since the connection's
// last SELECT (the implicit NOOP required by RFC 5465 section 3.1).
type notifyLog struct {
	mu     sync.Mutex
	next   uint64
	events map[string][]notifyChange
}

const notifyLogRingLimit = 256

func newNotifyLog() *notifyLog {
	return &notifyLog{events: make(map[string][]notifyChange)}
}

func (l *notifyLog) append(change *notifyChange) uint64 {
	l.mu.Lock()
	defer l.mu.Unlock()

	l.next++
	change.seqGlobal = l.next

	ring := l.events[change.mailbox]
	ring = append(ring, *change)
	if len(ring) > notifyLogRingLimit {
		ring = ring[len(ring)-notifyLogRingLimit:]
	}
	l.events[change.mailbox] = ring
	return l.next
}

func (l *notifyLog) latestSeq() uint64 {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.next
}

func (l *notifyLog) since(mailbox string, cursor uint64) []notifyChange {
	l.mu.Lock()
	defer l.mu.Unlock()

	ring := l.events[mailbox]
	var out []notifyChange
	for _, change := range ring {
		if change.seqGlobal > cursor {
			out = append(out, change)
		}
	}
	return out
}

// Notify is the server-side NOTIFY command handler (RFC 5465 restricted subset).
type Notify struct {
	commands.Notify
}

func (cmd *Notify) Handle(conn Conn) error {
	ctx := conn.Context()
	user := ctx.userSnapshot()
	if user == nil {
		return ErrNotAuthenticated
	}
	if !conn.Server().notifyAvailable() {
		return errors.New("NOTIFY extension is not enabled")
	}

	// Validation already happened in Parse; building the preferences only
	// resolves exact mailbox names and never fails for unknown names. The
	// replacement is atomic, so a rejected command leaves the old prefs in
	// place because Handle is never called for a parse/validation error.
	prefs := buildNotifyPrefs(&cmd.Notify, user)
	ctx.setNotifyPrefs(prefs)

	// Initial STATUS responses for watched non-selected mailboxes, before the
	// tagged OK.
	if cmd.Status {
		currentName := ""
		if selected := ctx.selectedMailbox(); selected != nil {
			currentName = selected.Name()
		}

		for _, name := range prefs.mailboxOrder {
			if name == currentName {
				// The selected mailbox is governed by the SELECTED group; the
				// explicit MAILBOXES list cannot override it.
				continue
			}

			mbox, err := user.GetMailbox(name)
			if err != nil {
				continue
			}

			items := []imap.StatusItem{
				imap.StatusMessages,
				imap.StatusUidNext,
				imap.StatusUidValidity,
			}
			if prefs.mailboxEvents.flags {
				items = append(items, imap.StatusUnseen)
			}

			status, err := mbox.Status(items)
			if err != nil {
				return err
			}
			if err := conn.WriteResp(&responses.Status{Mailbox: status}); err != nil {
				return err
			}
		}
	}

	// Process accumulated changes to the currently selected mailbox first
	// (implicit NOOP). They are projected through the SELECTED preferences
	// and written before the tagged OK.
	if prefs.selected != nil {
		if selected := ctx.selectedMailbox(); selected != nil {
			records := conn.Server().notifyLog.since(selected.Name(), ctx.notifyCursor)
			for i := range records {
				for _, res := range renderSelectedNotify(&records[i], prefs.selected) {
					if err := conn.WriteResp(res); err != nil {
						return err
					}
				}
			}
		}
	}

	return nil
}

// renderSelectedNotify projects one change for a connection with a SELECTED
// subscription.
func renderSelectedNotify(change *notifyChange, pref *notifySelectedPref) []imap.WriterTo {
	if pref == nil {
		return nil
	}
	events := pref.events

	switch change.kind {
	case notifyNew:
		if !events.new {
			return nil
		}
		batch := []imap.WriterTo{
			imap.NewUntaggedResp([]interface{}{change.messages, imap.RawString("EXISTS")}),
		}
		if len(events.newItems) > 0 {
			batch = append(batch, oneShotFetchResponse(change.snapshotMessage(events.newItems)))
		}
		return batch

	case notifyExpunged:
		if !events.expunged {
			return nil
		}
		return []imap.WriterTo{oneShotExpungeResponse(change.seq)}

	case notifyFlags:
		if !events.flags {
			return nil
		}
		// RFC 5465 section 5.1 requires UID and FLAGS in the unsolicited
		// FETCH for a selected-mailbox FlagChange.
		msg := change.snapshotMessage([]imap.FetchItem{imap.FetchUid, imap.FetchFlags})
		return []imap.WriterTo{oneShotFetchResponse(msg)}
	}

	return nil
}

// renderMailboxNotify projects one change for a connection watching a
// non-selected mailbox by exact name. Only STATUS responses are used.
func renderMailboxNotify(change *notifyChange, pref notifyMailboxPref) []imap.WriterTo {
	events := pref.events

	var items []imap.StatusItem
	switch change.kind {
	case notifyNew, notifyExpunged:
		if !events.new || !events.expunged {
			return nil
		}
		items = []imap.StatusItem{imap.StatusMessages, imap.StatusUidNext}

	case notifyFlags:
		if !events.flags {
			return nil
		}
		items = []imap.StatusItem{imap.StatusUnseen}

	default:
		return nil
	}

	status := imap.NewMailboxStatus(change.mailbox, items)
	status.Messages = change.messages
	status.UidNext = change.uidNext
	status.UidValidity = change.uidValidity
	status.Unseen = change.unseen

	return []imap.WriterTo{&responses.Status{Mailbox: status}}
}

// renderNotifyBatch decides the per-connection projection of a NotifyUpdate.
// The currently selected mailbox always wins for its own events: a MAILBOXES
// entry naming the selected mailbox never overrides the SELECTED rules.
func renderNotifyBatch(conn Conn, change *notifyChange, prefs *notifyPrefs) []imap.WriterTo {
	var selectedName string
	if selected := conn.Context().selectedMailbox(); selected != nil {
		selectedName = selected.Name()
	}

	if selectedName != "" && change.mailbox == selectedName {
		return renderSelectedNotify(change, prefs.selected)
	}

	if mailboxPref, ok := prefs.mailboxes[change.mailbox]; ok {
		return renderMailboxNotify(change, mailboxPref)
	}

	return nil
}

// legacyUpdateResponse renders a backend update using the classic go-imap
// unilateral response mapping. Each call builds fresh channels so the same
// update can be delivered to multiple connections without one consuming the
// response channel shared by another.
func legacyUpdateResponse(update backend.Update) imap.WriterTo {
	switch update := update.(type) {
	case *backend.StatusUpdate:
		return update.StatusResp

	case *backend.MailboxUpdate:
		return &responses.Select{Mailbox: update.MailboxStatus}

	case *backend.MailboxInfoUpdate:
		mailboxes := make(chan *imap.MailboxInfo, 1)
		mailboxes <- update.MailboxInfo
		close(mailboxes)
		return &responses.List{Mailboxes: mailboxes}

	case *backend.MessageUpdate:
		messages := make(chan *imap.Message, 1)
		messages <- update.Message
		close(messages)
		return &responses.Fetch{Messages: messages}

	case *backend.ExpungeUpdate:
		seqNums := make(chan uint32, 1)
		seqNums <- update.SeqNum
		close(seqNums)
		return &responses.Expunge{SeqNums: seqNums}

	case *backend.NotifyUpdate:
		change := notifyChangeFromUpdate(update)
		switch change.kind {
		case notifyNew:
			status := imap.NewMailboxStatus(change.mailbox, []imap.StatusItem{imap.StatusMessages})
			status.Messages = change.messages
			return &responses.Select{Mailbox: status}
		case notifyExpunged:
			return oneShotExpungeResponse(change.seq)
		case notifyFlags:
			items := []imap.FetchItem{imap.FetchFlags}
			if change.uidRequested {
				items = append(items, imap.FetchUid)
			}
			return oneShotFetchResponse(change.snapshotMessage(items))
		}
	}

	return nil
}

// dispatchUpdate fans one backend update out to all connections. Each
// connection gets its own response batch and projection; mailbox state locks
// are never held while writing to the network.
func (s *Server) dispatchUpdate(update backend.Update) {
	var change *notifyChange
	if notifyUpdate, ok := update.(*backend.NotifyUpdate); ok {
		change = notifyChangeFromUpdate(notifyUpdate)
		s.notifyLog.append(change)
	}

	s.locker.Lock()
	conns := make([]Conn, 0, len(s.conns))
	for conn := range s.conns {
		conns = append(conns, conn)
	}
	s.locker.Unlock()

	sends := make(chan struct{})
	wait := 0

	for _, conn := range conns {
		ctx := conn.Context()
		user := ctx.userSnapshot()

		if update.Username() != "" && (user == nil || user.Username() != update.Username()) {
			continue
		}

		prefs := ctx.getNotifyPrefs()

		var batch []imap.WriterTo
		if change != nil && prefs != nil {
			// Connection has used NOTIFY: only the registered subset is
			// pushed, with the connection's own projection.
			batch = renderNotifyBatch(conn, change, prefs)
		} else {
			// Connections that never used NOTIFY keep the classic behavior,
			// including the mailbox-scoped delivery filter.
			if update.Mailbox() != "" {
				selected := ctx.selectedMailbox()
				if selected == nil || selected.Name() != update.Mailbox() {
					continue
				}
			}

			res := legacyUpdateResponse(update)
			if res == nil {
				continue
			}
			batch = []imap.WriterTo{res}
		}

		// STORE ... .SILENT suppresses message FETCH responses on the
		// issuing connection, for both legacy and NOTIFY projections.
		if *conn.silent() {
			filtered := make([]imap.WriterTo, 0, len(batch))
			for _, res := range batch {
				if _, isFetch := res.(*responses.Fetch); isFetch {
					continue
				}
				filtered = append(filtered, res)
			}
			batch = filtered
		}

		if len(batch) == 0 {
			continue
		}

		conn := conn // Copy conn for the goroutine.
		wait++
		go func() {
			for _, res := range batch {
				if err := conn.WriteResp(res); err != nil {
					s.ErrorLog.Printf("cannot send update response: %v", err)
					break
				}
			}
			sends <- struct{}{}
		}()
	}

	if wait > 0 {
		go func() {
			for i := 0; i < wait; i++ {
				<-sends
			}
			close(update.Done())
		}()
	} else {
		close(update.Done())
	}
}
