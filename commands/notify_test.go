package commands

import (
	"bufio"
	"bytes"
	"strings"
	"testing"

	"github.com/emersion/go-imap"
)

func TestNotifyCodecRoundTrip(t *testing.T) {
	cmd := &Notify{
		Status: true,
		Groups: []*NotifyGroup{
			{
				Selector:      NotifySelectorSelected,
				Events:        []string{NotifyEventMessageNew, NotifyEventMessageExpunge, NotifyEventFlagChange},
				NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
			},
			{
				Selector:  NotifySelectorMailboxes,
				Mailboxes: []string{"Other", "Star*", "Pct%"},
				Events:    []string{NotifyEventMessageNew, NotifyEventMessageExpunge},
			},
		},
	}

	raw := cmd.Command()
	var buf bytes.Buffer
	w := imap.NewWriter(&buf)
	if err := raw.WriteTo(w); err != nil {
		t.Fatalf("write command: %v", err)
	}
	line := strings.TrimSpace(buf.String())
	t.Logf("encoded: %s", line)

	// Parse the encoded line back through the same field parser the server
	// uses: split tag/name and feed the remaining fields to Notify.Parse.
	parsed := &imap.Command{}
	fields, err := parseCommandLine(line)
	if err != nil {
		t.Fatalf("parse line: %v", err)
	}
	if err := parsed.Parse(fields); err != nil {
		t.Fatalf("imap.Command.Parse: %v", err)
	}

	got := &Notify{}
	if err := got.Parse(parsed.Arguments); err != nil {
		t.Fatalf("Notify.Parse: %v", err)
	}
	if !got.Status || len(got.Groups) != 2 {
		t.Fatalf("bad parsed command: %+v", got)
	}
	sel := got.Groups[0]
	if sel.Selector != NotifySelectorSelected || len(sel.Events) != 3 ||
		len(sel.NewFetchItems) != 2 || sel.NewFetchItems[0] != imap.FetchUid || sel.NewFetchItems[1] != imap.FetchFlags {
		t.Fatalf("bad SELECTED group: %+v", sel)
	}
	mbx := got.Groups[1]
	if mbx.Selector != NotifySelectorMailboxes ||
		len(mbx.Mailboxes) != 3 || mbx.Mailboxes[0] != "Other" ||
		mbx.Mailboxes[1] != "Star*" || mbx.Mailboxes[2] != "Pct%" {
		t.Fatalf("bad MAILBOXES group: %+v", mbx)
	}
}

func TestNotifyNoneCodec(t *testing.T) {
	cmd := &Notify{None: true}
	raw := cmd.Command()
	if raw.Name != "NOTIFY" || len(raw.Arguments) != 1 {
		t.Fatalf("bad NONE command: %+v", raw)
	}

	got := &Notify{}
	if err := got.Parse([]interface{}{"NONE"}); err != nil {
		t.Fatalf("Parse NONE: %v", err)
	}
	if !got.None {
		t.Fatalf("expected None=true: %+v", got)
	}
}

func TestNotifyParseRejectsUnsupported(t *testing.T) {
	selectedPair := []interface{}{"SELECTED", []interface{}{"MessageNew", "MessageExpunge"}}
	mailboxPair := func(names ...interface{}) []interface{} {
		return []interface{}{"MAILBOXES", names, []interface{}{"MessageNew", "MessageExpunge"}}
	}

	cases := map[string][]interface{}{
		"unknown form": {
			"FOO",
		},
		"NONE with arguments": {
			"NONE", "EXTRA",
		},
		"SELECTED-DELAYED selector": {
			"SET",
			[]interface{}{"SELECTED-DELAYED", []interface{}{"MessageNew", "MessageExpunge"}},
		},
		"PERSONAL selector": {
			"SET",
			[]interface{}{"PERSONAL", []interface{}{"MessageNew", "MessageExpunge"}},
		},
		"SUBTREE selector": {
			"SET",
			[]interface{}{"SUBTREE", []interface{}{"Lists"}, []interface{}{"MessageNew", "MessageExpunge"}},
		},
		"unsupported event": {
			"SET",
			[]interface{}{"SELECTED", []interface{}{"AnnotationChange"}},
		},
		"MessageNew without Expunge": {
			"SET",
			[]interface{}{"SELECTED", []interface{}{"MessageNew"}},
		},
		"MessageExpunge without New": {
			"SET",
			[]interface{}{"SELECTED", []interface{}{"MessageExpunge"}},
		},
		"FlagChange without pair": {
			"SET",
			[]interface{}{"SELECTED", []interface{}{"FlagChange"}},
		},
		"bad fetch attribute": {
			"SET",
			[]interface{}{"SELECTED", []interface{}{"MessageNew", []interface{}{"BODY"}, "MessageExpunge"}},
		},
		"fetch attributes on MAILBOXES": {
			"SET",
			[]interface{}{"MAILBOXES", []interface{}{"Other"}, []interface{}{"MessageNew", []interface{}{"UID"}, "MessageExpunge"}},
		},
		"MAILBOXES without names": {
			"SET",
			[]interface{}{"MAILBOXES", []interface{}{}, []interface{}{"MessageNew", "MessageExpunge"}},
		},
		"two SELECTED groups": {
			"SET",
			selectedPair,
			selectedPair,
		},
		"two MAILBOXES groups": {
			"SET",
			mailboxPair("A"),
			mailboxPair("B"),
		},
		"empty SET": {
			"SET",
		},
	}

	for name, fields := range cases {
		t.Run(name, func(t *testing.T) {
			cmd := &Notify{}
			if err := cmd.Parse(fields); err == nil {
				t.Fatalf("expected parse/validation error for %s, got %+v", name, cmd)
			} else {
				t.Logf("%s rejected: %v", name, err)
			}
		})
	}
}

// parseCommandLine splits a written command line into the fields expected by
// imap.Command.Parse using the package's own reader.
func parseCommandLine(line string) ([]interface{}, error) {
	r := imap.NewReader(bufio.NewReader(strings.NewReader(line + "\r\n")))
	return r.ReadFields()
}
