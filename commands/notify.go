package commands

import (
	"errors"
	"fmt"
	"strings"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/utf7"
)

// NOTIFY command constants for the restricted RFC 5465 subset implemented by
// go-imap.
//
// The supported grammar is:
//
//	NOTIFY NONE
//	NOTIFY SET [STATUS] event-group+
//	event-group = "(" selector events ")"
//	selector    = "SELECTED" | "MAILBOXES" mailbox+
//	events      = "NONE" | "(" event+ ")"
//	event       = "MessageNew" ["(" fetch-item+ ")"]
//	            | "MessageExpunge" | "FlagChange"
//
// Only one SELECTED and one MAILBOXES group are accepted. MAILBOXES takes one
// or more exact mailbox names: the LIST wildcards '*' and '%' are treated as
// literal characters. MessageNew and MessageExpunge must be requested together
// and FlagChange requires the pair. The MessageNew fetch attribute list is
// only accepted on SELECTED and is restricted to UID and FLAGS.
//
// SELECTED-DELAYED, the PERSONAL/INBOXES/SUBSCRIBED/SUBTREE selectors,
// AnnotationChange/MailboxName/SubscriptionChange/MailboxMetadataChange/
// ServerMetadataChange events and any other fetch attribute are explicitly
// rejected.
const (
	// NotifySelectorSelected selects the mailbox currently selected on the
	// connection, whatever it is at event delivery time.
	NotifySelectorSelected = "SELECTED"
	// NotifySelectorMailboxes selects one or more exact mailbox names.
	NotifySelectorMailboxes = "MAILBOXES"

	// NotifyEventNone is the NONE event specifier.
	NotifyEventNone = "NONE"
	// NotifyEventMessageNew covers new/appended/copied messages.
	NotifyEventMessageNew = "MessageNew"
	// NotifyEventMessageExpunge covers permanent message removals.
	NotifyEventMessageExpunge = "MessageExpunge"
	// NotifyEventFlagChange covers flag changes.
	NotifyEventFlagChange = "FlagChange"
)

// NotifyGroup is one "(selector events)" event-group of a NOTIFY SET command.
type NotifyGroup struct {
	// Selector is either NotifySelectorSelected or NotifySelectorMailboxes.
	Selector string

	// Mailboxes are the exact mailbox names for the NotifySelectorMailboxes
	// selector. '*' and '%' are literal name characters, never wildcards.
	Mailboxes []string

	// None is true when the group uses the NONE event specifier.
	None bool

	// Events are the requested event names, in wire order. Supported values
	// are NotifyEventMessageNew, NotifyEventMessageExpunge and
	// NotifyEventFlagChange.
	Events []string

	// NewFetchItems are the FETCH items attached to a MessageNew event. Only
	// imap.FetchUid and imap.FetchFlags are supported, and only for the
	// SELECTED selector.
	NewFetchItems []imap.FetchItem
}

// Notify is a NOTIFY command, as defined in RFC 5465, restricted to the
// documented subset.
type Notify struct {
	// None encodes the "NOTIFY NONE" form.
	None bool

	// Status encodes the optional STATUS indicator on a SET command.
	Status bool

	// Groups are the event-groups of a SET command. At most one SELECTED
	// group and one MAILBOXES group are allowed.
	Groups []*NotifyGroup
}

func notifyAtomString(f interface{}) (string, bool) {
	switch v := f.(type) {
	case string:
		return v, true
	case imap.RawString:
		return string(v), true
	default:
		return "", false
	}
}

// Command implements imap.Commander.
func (cmd *Notify) Command() *imap.Command {
	if cmd.None {
		return &imap.Command{
			Name:      "NOTIFY",
			Arguments: []interface{}{imap.RawString(NotifyEventNone)},
		}
	}

	args := []interface{}{imap.RawString("SET")}
	if cmd.Status {
		args = append(args, imap.RawString("STATUS"))
	}
	for _, group := range cmd.Groups {
		args = append(args, group.formatFields())
	}

	return &imap.Command{Name: "NOTIFY", Arguments: args}
}

func (g *NotifyGroup) formatFields() []interface{} {
	group := []interface{}{imap.RawString(strings.ToUpper(g.Selector))}

	if strings.EqualFold(g.Selector, NotifySelectorMailboxes) {
		names := make([]interface{}, len(g.Mailboxes))
		for i, name := range g.Mailboxes {
			encoded, _ := utf7.Encoding.NewEncoder().String(name)
			names[i] = imap.FormatMailboxName(encoded)
		}
		group = append(group, names)
	}

	group = append(group, g.formatEvents())
	return group
}

func (g *NotifyGroup) formatEvents() interface{} {
	if g.None || len(g.Events) == 0 {
		return imap.RawString(NotifyEventNone)
	}

	events := make([]interface{}, 0, len(g.Events)+1)
	for _, event := range g.Events {
		events = append(events, imap.RawString(event))
		if strings.EqualFold(event, NotifyEventMessageNew) && len(g.NewFetchItems) > 0 {
			items := make([]interface{}, len(g.NewFetchItems))
			for i, item := range g.NewFetchItems {
				items[i] = imap.RawString(string(item))
			}
			events = append(events, items)
		}
	}
	return events
}

// Parse parses a NOTIFY command from parsed IMAP fields.
func (cmd *Notify) Parse(fields []interface{}) error {
	if len(fields) == 0 {
		return errors.New("NOTIFY: missing arguments")
	}

	first, ok := notifyAtomString(fields[0])
	if !ok {
		return errors.New("NOTIFY: invalid command form")
	}

	switch strings.ToUpper(first) {
	case NotifyEventNone:
		if len(fields) != 1 {
			return errors.New("NOTIFY NONE does not take arguments")
		}
		cmd.None = true
		return nil
	case "SET":
	default:
		return fmt.Errorf("NOTIFY: unknown form %q: expected SET or NONE", first)
	}

	i := 1
	if i < len(fields) {
		if atom, ok := notifyAtomString(fields[i]); ok && strings.EqualFold(atom, "STATUS") {
			cmd.Status = true
			i++
		}
	}

	for ; i < len(fields); i++ {
		groupFields, ok := fields[i].([]interface{})
		if !ok {
			return errors.New("NOTIFY SET: event-group must be a parenthesized list")
		}

		group, err := parseNotifyGroup(groupFields)
		if err != nil {
			return err
		}
		cmd.Groups = append(cmd.Groups, group)
	}

	if len(cmd.Groups) == 0 {
		return errors.New("NOTIFY SET: at least one event-group is required")
	}

	return cmd.validate()
}

func parseNotifyGroup(fields []interface{}) (*NotifyGroup, error) {
	if len(fields) < 2 {
		return nil, errors.New("NOTIFY event-group: not enough fields")
	}

	selector, ok := notifyAtomString(fields[0])
	if !ok {
		return nil, errors.New("NOTIFY event-group: invalid selector")
	}

	group := &NotifyGroup{Selector: strings.ToUpper(selector)}

	switch group.Selector {
	case NotifySelectorSelected:
		if len(fields) != 2 {
			return nil, errors.New("NOTIFY SELECTED group must be (SELECTED events)")
		}
		if err := parseNotifyEvents(fields[1], group, true); err != nil {
			return nil, err
		}

	case NotifySelectorMailboxes:
		if len(fields) < 3 {
			return nil, errors.New("NOTIFY MAILBOXES group must be (MAILBOXES mailbox... events)")
		}

		mailboxFields := fields[1]
		eventsField := fields[len(fields)-1]

		switch mailboxes := mailboxFields.(type) {
		case []interface{}:
			for _, field := range mailboxes {
				name, err := parseNotifyMailboxName(field)
				if err != nil {
					return nil, err
				}
				group.Mailboxes = append(group.Mailboxes, name)
			}
		default:
			name, err := parseNotifyMailboxName(mailboxFields)
			if err != nil {
				return nil, err
			}
			group.Mailboxes = append(group.Mailboxes, name)
		}

		if len(group.Mailboxes) == 0 {
			return nil, errors.New("NOTIFY MAILBOXES: at least one mailbox name is required")
		}

		if err := parseNotifyEvents(eventsField, group, false); err != nil {
			return nil, err
		}

	default:
		return nil, fmt.Errorf(
			"NOTIFY selector %q is not supported by this restricted implementation (only SELECTED and MAILBOXES are supported; SELECTED-DELAYED, PERSONAL, INBOXES, SUBSCRIBED and SUBTREE are not)",
			selector,
		)
	}

	return group, nil
}

func parseNotifyMailboxName(field interface{}) (string, error) {
	encoded, err := imap.ParseString(field)
	if err != nil {
		return "", fmt.Errorf("NOTIFY mailbox name: %v", err)
	}
	name, err := utf7.Encoding.NewDecoder().String(encoded)
	if err != nil {
		return "", fmt.Errorf("NOTIFY mailbox name: %v", err)
	}
	return imap.CanonicalMailboxName(name), nil
}

func parseNotifyEvents(field interface{}, group *NotifyGroup, selected bool) error {
	if atom, ok := notifyAtomString(field); ok {
		if strings.EqualFold(atom, NotifyEventNone) {
			group.None = true
			return nil
		}
		return fmt.Errorf("NOTIFY events: expected a parenthesized event list or NONE, got %q", atom)
	}

	events, ok := field.([]interface{})
	if !ok {
		return errors.New("NOTIFY events: must be a parenthesized list or NONE")
	}

	for j := 0; j < len(events); j++ {
		name, ok := notifyAtomString(events[j])
		if !ok {
			return errors.New("NOTIFY events: invalid event name")
		}

		switch strings.ToUpper(name) {
		case strings.ToUpper(NotifyEventMessageNew):
			group.Events = append(group.Events, NotifyEventMessageNew)

			// A fetch attribute list may follow MessageNew.
			if j+1 < len(events) {
				if items, isList := events[j+1].([]interface{}); isList {
					if !selected {
						return errors.New("NOTIFY: MessageNew fetch attributes are only allowed with the SELECTED selector")
					}
					for _, itemField := range items {
						item, ok := notifyAtomString(itemField)
						if !ok {
							return errors.New("NOTIFY: invalid MessageNew fetch attribute")
						}
						fetchItem := imap.FetchItem(strings.ToUpper(item))
						if fetchItem != imap.FetchUid && fetchItem != imap.FetchFlags {
							return fmt.Errorf("NOTIFY: MessageNew fetch attribute %q is not supported (only UID and FLAGS)", item)
						}
						group.NewFetchItems = append(group.NewFetchItems, fetchItem)
					}
					j++
				}
			}

		case strings.ToUpper(NotifyEventMessageExpunge):
			group.Events = append(group.Events, NotifyEventMessageExpunge)

		case strings.ToUpper(NotifyEventFlagChange):
			group.Events = append(group.Events, NotifyEventFlagChange)

		default:
			return fmt.Errorf(
				"NOTIFY event %q is not supported by this restricted implementation (supported events: MessageNew, MessageExpunge, FlagChange and NONE)",
				name,
			)
		}
	}

	return nil
}

// validate enforces the subset's cross-field rules.
func (cmd *Notify) validate() error {
	selectedGroups := 0
	mailboxGroups := 0

	for _, group := range cmd.Groups {
		switch group.Selector {
		case NotifySelectorSelected:
			selectedGroups++
		case NotifySelectorMailboxes:
			mailboxGroups++
		}

		if group.None {
			if len(group.Events) != 0 || len(group.NewFetchItems) != 0 {
				return errors.New("NOTIFY: NONE cannot be combined with other events")
			}
			continue
		}

		hasMessageNew := false
		hasMessageExpunge := false
		for _, event := range group.Events {
			switch event {
			case NotifyEventMessageNew:
				hasMessageNew = true
			case NotifyEventMessageExpunge:
				hasMessageExpunge = true
			}
		}

		if !hasMessageNew || !hasMessageExpunge {
			return errors.New("NOTIFY: MessageNew and MessageExpunge must always be specified together")
		}
	}

	if selectedGroups > 1 {
		return errors.New("NOTIFY: at most one SELECTED event-group is allowed")
	}
	if mailboxGroups > 1 {
		return errors.New("NOTIFY: at most one MAILBOXES event-group is allowed")
	}

	return nil
}
