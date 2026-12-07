package smtp

import (
	"errors"
	"reflect"
	"strings"
	"testing"

	"github.com/mailhog/data"
)

func authorProtocol(t *testing.T) *Protocol {
	t.Helper()
	p := NewProtocol()
	p.LogHandler = func(string, ...interface{}) {}
	if r := p.Start(); r.Status != 220 {
		t.Fatal(r)
	}
	return p
}

func authorCommand(t *testing.T, p *Protocol, text string, want int) *Reply {
	t.Helper()
	r := p.ProcessCommand(text)
	if r == nil || r.Status != want {
		t.Fatalf("%q: got %#v want %d", text, r, want)
	}
	return r
}

func authorFeed(t *testing.T, p *Protocol, parts []string) ([]int, string) {
	t.Helper()
	pending := ""
	var replies []int
	for _, part := range parts {
		pending += part
		for len(pending) > 0 {
			before := pending
			rest, r := p.Parse(pending)
			pending = rest
			if r != nil {
				replies = append(replies, r.Status)
			}
			if rest == before {
				break
			}
		}
	}
	return replies, pending
}

func TestBaseline_DataPipeline(t *testing.T) {
	p := authorProtocol(t)
	var got []*data.SMTPMessage
	p.ValidateRecipientHandler = func(s string) bool { return s != "denied@example" }
	p.MessageReceivedHandler = func(m *data.SMTPMessage) (string, error) {
		snapshot := *m
		snapshot.To = append([]string(nil), m.To...)
		got = append(got, &snapshot)
		return "saved", nil
	}
	wire := "EHLO sender\r\nMAIL FROM:<one@example>\r\nRCPT TO:<denied@example>\r\nRCPT TO:<ok@example>\r\nDATA\r\nhello\r\n..dot\r\n.\r\nMAIL FROM:<two@example>\r\nRCPT TO:<next@example>\r\nDATA\r\nsecond\r\n.\r\nNOOP\r\n"
	parts := make([]string, len(wire))
	for i := range wire {
		parts[i] = wire[i : i+1]
	}
	statuses, remaining := authorFeed(t, p, parts)
	want := []int{250, 250, 550, 250, 354, 250, 250, 250, 354, 250, 250}
	if !reflect.DeepEqual(statuses, want) || remaining != "" {
		t.Fatalf("statuses=%v remaining=%q", statuses, remaining)
	}
	if len(got) != 2 || got[0].Data != "hello\r\n.dot" || got[1].Data != "second" || got[0].From != "one@example" || got[1].From != "two@example" || !reflect.DeepEqual(got[0].To, []string{"ok@example"}) {
		t.Fatalf("messages=%+v", got)
	}
	if p.State != MAIL || p.Message.From != "" || p.Message.Data != "" || len(p.Message.To) != 0 {
		t.Fatalf("uncleared state=%v message=%+v", p.State, p.Message)
	}
	t.Log("BASELINE DATA pipeline recipient filtering OK")
}

func TestBaseline_StorageFailure(t *testing.T) {
	p := authorProtocol(t)
	calls := 0
	p.MessageReceivedHandler = func(m *data.SMTPMessage) (string, error) {
		calls++
		if calls == 1 {
			return "", errors.New("disk unavailable")
		}
		if m.From != "new@example" || m.Data != "new" {
			t.Errorf("old transaction leaked: %+v", m)
		}
		return "next", nil
	}
	wire := "EHLO sender\r\nMAIL FROM:<old@example>\r\nRCPT TO:<ok@example>\r\nDATA\r\nold\r\n.\r\nMAIL FROM:<new@example>\r\nRCPT TO:<ok@example>\r\nDATA\r\nnew\r\n.\r\n"
	statuses, rest := authorFeed(t, p, []string{wire})
	if !reflect.DeepEqual(statuses, []int{250, 250, 250, 354, 452, 250, 250, 354, 250}) || rest != "" || calls != 2 || p.State != MAIL {
		t.Fatalf("statuses=%v rest=%q calls=%d state=%v", statuses, rest, calls, p.State)
	}
	t.Log("BASELINE storage failure recovery OK")
}

func TestBaseline_TLSReset(t *testing.T) {
	p := authorProtocol(t)
	p.TLSHandler = func(done func(bool)) (*Reply, func(), bool) { return nil, func() { done(true) }, true }
	ehlo := authorCommand(t, p, "EHLO before", 250)
	if !strings.Contains(strings.Join(ehlo.Lines(), ""), "STARTTLS") {
		t.Fatal("STARTTLS absent")
	}
	authorCommand(t, p, "MAIL FROM:<old@example>", 250)
	authorCommand(t, p, "RCPT TO:<old@example>", 250)
	reply := authorCommand(t, p, "STARTTLS", 220)
	if reply.Done == nil || !p.TLSPending || p.TLSUpgraded {
		t.Fatal("upgrade timing")
	}
	reply.Done()
	if !p.TLSUpgraded || p.State != ESTABLISH || p.Message.From != "" || len(p.Message.To) != 0 {
		t.Fatalf("post-upgrade state=%v message=%+v", p.State, p.Message)
	}
	after := authorCommand(t, p, "EHLO after", 250)
	if strings.Contains(strings.Join(after.Lines(), ""), "STARTTLS") {
		t.Fatal("upgrade advertised twice")
	}
	t.Log("BASELINE TLS callback state reset OK")
}

func TestBaseline_DefaultCapabilities(t *testing.T) {
	p := authorProtocol(t)
	reply := authorCommand(t, p, "EHLO sender", 250)
	if strings.Contains(strings.Join(reply.Lines(), ""), "CHUNKING") {
		t.Fatal("default changed")
	}
	authorCommand(t, p, "MAIL FROM:<from@example>", 250)
	authorCommand(t, p, "RCPT TO:<to@example>", 250)
	r := p.ProcessCommand("BDAT 0 LAST")
	if r == nil || r.Status < 400 {
		t.Fatalf("default BDAT accepted: %#v", r)
	}
	if p.State != RCPT || p.Message.From != "from@example" || len(p.Message.To) != 1 {
		t.Fatal("unknown command damaged envelope")
	}
	t.Log("BASELINE BDAT absent OK")
}
