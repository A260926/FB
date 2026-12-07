package client

import (
	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/commands"
	"github.com/emersion/go-imap/responses"
)

// NotifyEvents selects the message events watched by a NOTIFY group.
//
// In the RFC 5465 subset supported by go-imap, MessageNew and MessageExpunge
// must be enabled together; FlagChange may additionally be enabled.
type NotifyEvents struct {
	// MessageNew requests notifications for new, appended and copied messages.
	MessageNew bool
	// MessageExpunge requests notifications for permanently removed messages.
	MessageExpunge bool
	// FlagChange requests notifications for flag changes.
	FlagChange bool
}

// notifyEventNames encodes the enabled events in the canonical wire order.
func notifyEventNames(events NotifyEvents) []string {
	var names []string
	if events.MessageNew {
		names = append(names, commands.NotifyEventMessageNew)
	}
	if events.MessageExpunge {
		names = append(names, commands.NotifyEventMessageExpunge)
	}
	if events.FlagChange {
		names = append(names, commands.NotifyEventFlagChange)
	}
	return names
}

// NotifySelected configures the SELECTED event-group.
//
// The SELECTED selector always refers to the mailbox currently selected on the
// connection, even if it changes after the subscription is installed.
type NotifySelected struct {
	// Events are the requested events for the selected mailbox.
	Events NotifyEvents
	// NewFetchItems are the FETCH data items returned after a MessageNew
	// event for the selected mailbox. Only imap.FetchUid and imap.FetchFlags
	// are supported.
	NewFetchItems []imap.FetchItem
	// None sends the "SELECTED NONE" group, explicitly disabling message
	// events for the selected mailbox.
	None bool
}

// NotifyMailboxes configures the single MAILBOXES event-group.
//
// Names are exact mailbox names: the LIST wildcard characters '*' and '%' are
// treated as literal name characters. Mailboxes that do not exist when the
// command is processed are ignored by the server.
type NotifyMailboxes struct {
	// Names are the exact mailbox names to watch.
	Names []string
	// Events are the requested events for all listed mailboxes.
	Events NotifyEvents
	// None sends the "MAILBOXES (...) NONE" group.
	None bool
}

// NotifyPreferences is the typed description of a NOTIFY SET subscription for
// the restricted RFC 5465 subset.
type NotifyPreferences struct {
	// Status adds the optional STATUS indicator: the server returns an initial
	// STATUS response for every watched non-selected mailbox before the
	// tagged OK.
	Status bool
	// Selected configures the SELECTED group. A nil value omits the SELECTED
	// group, which is equivalent to requesting no message events for the
	// currently selected mailbox.
	Selected *NotifySelected
	// Mailboxes configures the MAILBOXES group. A nil value omits it.
	Mailboxes *NotifyMailboxes
}

// NotifyStatusCollector collects the untagged STATUS responses that precede
// the tagged OK of a NOTIFY SET command. It lets other untagged responses
// (e.g. accumulated selected-mailbox changes) fall through to the client's
// unilateral update handler.
type NotifyStatusCollector struct {
	statuses []*imap.MailboxStatus
}

func (h *NotifyStatusCollector) Handle(resp imap.Resp) error {
	res := &responses.Status{Mailbox: new(imap.MailboxStatus)}
	if err := res.Handle(resp); err != nil {
		return err
	}
	h.statuses = append(h.statuses, res.Mailbox)
	return nil
}

// NotifySet sends a NOTIFY SET command and atomically replaces the previous
// NOTIFY preferences of this connection on success.
//
// When prefs.Status is set, the initial untagged STATUS responses for the
// watched non-selected mailboxes (returned before the tagged OK) are returned.
// Accumulated changes to the currently selected mailbox are processed first
// and are delivered through Client.Updates as regular unilateral updates.
//
// If the server rejects the command (tagged NO or BAD), the returned error is
// non-nil and the server keeps the previous preferences.
//
// This implements only the documented RFC 5465 subset: SELECTED and MAILBOXES
// selectors (at most one group each), NONE or the MessageNew+MessageExpunge
// pair with optional FlagChange, and SELECTED MessageNew attributes limited to
// UID and FLAGS. Other selectors, events and fetch attributes are rejected by
// the server.
func (c *Client) NotifySet(prefs *NotifyPreferences) ([]*imap.MailboxStatus, error) {
	cmd := &commands.Notify{Status: prefs.Status}

	if prefs.Selected != nil {
		group := &commands.NotifyGroup{Selector: commands.NotifySelectorSelected}
		if prefs.Selected.None {
			group.None = true
		} else {
			group.Events = notifyEventNames(prefs.Selected.Events)
			group.NewFetchItems = prefs.Selected.NewFetchItems
		}
		cmd.Groups = append(cmd.Groups, group)
	}

	if prefs.Mailboxes != nil {
		group := &commands.NotifyGroup{
			Selector:  commands.NotifySelectorMailboxes,
			Mailboxes: append([]string(nil), prefs.Mailboxes.Names...),
		}
		if prefs.Mailboxes.None {
			group.None = true
		} else {
			group.Events = notifyEventNames(prefs.Mailboxes.Events)
		}
		cmd.Groups = append(cmd.Groups, group)
	}

	collector := new(NotifyStatusCollector)
	status, err := c.execute(cmd, collector)
	if err != nil {
		return nil, err
	}
	if err := status.Err(); err != nil {
		return collector.statuses, err
	}
	return collector.statuses, nil
}

// NotifyNone sends a NOTIFY NONE command, cancelling all NOTIFY event
// subscriptions for this connection. After a successful call, no further
// NOTIFY notifications are pushed (including while IDLE is active) until a
// new NotifySet is issued.
func (c *Client) NotifyNone() error {
	status, err := c.execute(&commands.Notify{None: true}, nil)
	if err != nil {
		return err
	}
	return status.Err()
}
