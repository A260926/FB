// Copyright (c) 2026 Ergo Chat contributors
// released under the MIT license

package irc

import (
	"bufio"
	"fmt"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/ergochat/ergo/task_support/taskcheck"
	"github.com/ergochat/irc-go/ircmsg"
	"gopkg.in/yaml.v2"
)

// Capability and tag names exercised by the message-edit extension.
const (
	meCapEdit   = "ergo.chat/message-edit"
	meCapTags   = "message-tags"
	meCapTime   = "server-time"
	meCapBatch  = "batch"
	meCapHist   = "draft/chathistory"
	meCapRedact = "draft/message-redaction"
	meCapAcct   = "account-tag"
	meCapEcho   = "echo-message"

	meRevisionTag  = "ergo.chat/revision"
	meEditedAtTag  = "ergo.chat/edited-at"
	meBarrierToken = "me-barrier"
)

var (
	// meFullCaps negotiates everything the edit tests need.
	meFullCaps = []string{meCapTags, meCapTime, meCapBatch, meCapHist, meCapRedact, meCapEdit, meCapAcct}
	meEditCaps = []string{meCapTags, meCapTime, meCapBatch, meCapHist, meCapEdit, meCapAcct}
	meHistCaps = []string{meCapTags, meCapTime, meCapBatch, meCapHist, meCapAcct}
	meJoinCaps = []string{meCapTags, meCapTime, meCapBatch, meCapEdit}

	meBarrierSeq atomic.Uint64
)

type meAuth struct {
	account  string
	password string
}

// mePeer is a real IRC client session driven over a TCP connection to the
// production server binary. It never implements any server-side behavior.
type mePeer struct {
	t       *testing.T
	nick    string
	conn    net.Conn
	reader  *bufio.Reader
	in      chan ircmsg.Message
	logMu   sync.Mutex
	log     []ircmsg.Message
	writeMu sync.Mutex
	closed  atomic.Bool
}

func meDial(t *testing.T, address, nick, user string, caps []string, auth *meAuth) *mePeer {
	t.Helper()
	conn, err := net.Dial("tcp", address)
	if err != nil {
		t.Fatalf("dial %s: %v", address, err)
	}
	p := &mePeer{
		t:      t,
		nick:   nick,
		conn:   conn,
		reader: bufio.NewReader(conn),
		in:     make(chan ircmsg.Message, 4096),
	}
	t.Cleanup(func() { _ = conn.Close() })
	go p.readLoop()

	p.send("CAP LS 302")
	if auth != nil {
		// PASS account:password authenticates a second (multiclient) session
		// of an already-registered account before NICK/USER completion.
		p.send("PASS " + auth.account + ":" + auth.password)
	}
	p.send("NICK " + nick)
	if user == "" {
		user = nick
	}
	p.send("USER " + user + " 0 * :message-edit test peer")
	if len(caps) > 0 {
		p.send("CAP REQ :" + strings.Join(caps, " "))
	}
	p.send("CAP END")
	p.expect(10*time.Second, func(m ircmsg.Message) bool { return m.Command == "001" })
	return p
}

func (p *mePeer) readLoop() {
	for {
		line, err := p.reader.ReadString('\n')
		if err != nil {
			return
		}
		m, err := ircmsg.ParseLine(strings.TrimRight(line, "\r\n"))
		if err != nil {
			p.t.Errorf("parse IRC line %q: %v", line, err)
			return
		}
		if m.Command == "PING" && len(m.Params) > 0 {
			p.send("PONG :" + m.Params[len(m.Params)-1])
			continue
		}
		p.logMu.Lock()
		p.log = append(p.log, m)
		p.logMu.Unlock()
		p.in <- m
	}
}

func (p *mePeer) send(line string) {
	p.t.Helper()
	p.writeMu.Lock()
	defer p.writeMu.Unlock()
	_ = p.conn.SetWriteDeadline(time.Now().Add(5 * time.Second))
	if _, err := fmt.Fprintf(p.conn, "%s\r\n", line); err != nil {
		p.t.Fatalf("[%s] write %q: %v", p.nick, line, err)
	}
}

// expect consumes messages until match returns true; the returned slice
// includes every message read up to and including the match.
func (p *mePeer) expect(timeout time.Duration, match func(ircmsg.Message) bool) []ircmsg.Message {
	p.t.Helper()
	got, ok := p.tryExpect(timeout, match)
	if !ok {
		p.t.Fatalf("[%s] expect timeout after %s; consumed %d messages", p.nick, timeout, len(got))
	}
	return got
}

// tryExpect is the goroutine-safe variant that reports a timeout instead of
// calling t.Fatal, used by synchronized race workers.
func (p *mePeer) tryExpect(timeout time.Duration, match func(ircmsg.Message) bool) (got []ircmsg.Message, ok bool) {
	p.t.Helper()
	timer := time.NewTimer(timeout)
	defer timer.Stop()
	for {
		select {
		case m := <-p.in:
			got = append(got, m)
			if match(m) {
				return got, true
			}
		case <-timer.C:
			return got, false
		}
	}
}

func (p *mePeer) barrierToken() string {
	seq := meBarrierSeq.Add(1)
	return fmt.Sprintf("%s-%s-%d", meBarrierToken, p.nick, seq)
}

// sync sends a PING barrier and waits for the matching PONG. Because commands
// on one connection are processed in order, when the PONG arrives every
// server message enqueued before the barrier has been delivered.
func (p *mePeer) sync() {
	token := p.barrierToken()
	p.send("PING :" + token)
	p.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PONG" && len(m.Params) > 0 && m.Params[len(m.Params)-1] == token
	})
}

func (p *mePeer) snapshot() []ircmsg.Message {
	p.logMu.Lock()
	defer p.logMu.Unlock()
	out := make([]ircmsg.Message, len(p.log))
	copy(out, p.log)
	return out
}

func (p *mePeer) registerAccount(account, password string) {
	p.send(fmt.Sprintf("REGISTER %s %s@example.com %s", account, account, password))
	p.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "REGISTER" && len(m.Params) > 0 && m.Params[0] == "SUCCESS"
	})
}

func (p *mePeer) join(ch string) {
	p.send("JOIN " + ch)
	p.expect(8*time.Second, func(m ircmsg.Message) bool {
		if m.Command != "366" {
			return false
		}
		for _, param := range m.Params {
			if param == ch {
				return true
			}
		}
		return false
	})
}

// chathistory sends a raw CHATHISTORY query and collects through the closing
// BATCH line of the response.
func (p *mePeer) chathistory(query string) []ircmsg.Message {
	p.send("CHATHISTORY " + query)
	return p.expect(10*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "BATCH" && len(m.Params) > 0 && strings.HasPrefix(m.Params[0], "-")
	})
}

func meTag(m ircmsg.Message, name string) (present bool, value string) {
	return m.GetTag(name)
}

// meFailCode returns the code of a `FAIL MSGEDIT <code> ...` reply.
func meFailCode(m ircmsg.Message) (string, bool) {
	if m.Command != "FAIL" || len(m.Params) < 2 || m.Params[0] != msgEditCommand {
		return "", false
	}
	return m.Params[1], true
}

func meFailMsgid(m ircmsg.Message) string {
	if m.Command != "FAIL" || len(m.Params) < 4 || m.Params[0] != msgEditCommand {
		return ""
	}
	// FAIL MSGEDIT <code> <#channel> <msgid> :<description>
	return m.Params[3]
}

// meEditEvents returns all MSGEDIT events for msgid in msgs.
func meEditEvents(msgs []ircmsg.Message, msgid string) []ircmsg.Message {
	var out []ircmsg.Message
	for _, m := range msgs {
		if m.Command == msgEditCommand && len(m.Params) >= 4 && m.Params[1] == msgid {
			out = append(out, m)
		}
	}
	return out
}

// meRedactEvents returns all REDACT events for targetmsgid in msgs.
func meRedactEvents(msgs []ircmsg.Message, msgid string) []ircmsg.Message {
	var out []ircmsg.Message
	for _, m := range msgs {
		if m.Command == "REDACT" && len(m.Params) >= 2 && m.Params[1] == msgid {
			out = append(out, m)
		}
	}
	return out
}

// meHistoryMsg finds the replayed PRIVMSG carrying the given original msgid.
func meHistoryMsg(msgs []ircmsg.Message, msgid string) *ircmsg.Message {
	for i := range msgs {
		m := &msgs[i]
		if m.Command == "PRIVMSG" {
			if present, id := m.GetTag("msgid"); present && id == msgid {
				return m
			}
		}
	}
	return nil
}

func meWaitEditEvent(p *mePeer, msgid, revision string) (ircmsg.Message, bool) {
	got, ok := p.tryExpect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == msgEditCommand && len(m.Params) >= 4 &&
			m.Params[1] == msgid && m.Params[2] == revision
	})
	if !ok {
		return ircmsg.Message{}, false
	}
	for i := len(got) - 1; i >= 0; i-- {
		m := got[i]
		if m.Command == msgEditCommand && len(m.Params) >= 4 && m.Params[1] == msgid && m.Params[2] == revision {
			return m, true
		}
	}
	return ircmsg.Message{}, false
}

func meWaitFail(p *mePeer, code, msgid string) (ircmsg.Message, bool) {
	got, ok := p.tryExpect(8*time.Second, func(m ircmsg.Message) bool {
		c, isFail := meFailCode(m)
		return isFail && c == code && (msgid == "" || meFailMsgid(m) == msgid)
	})
	if !ok {
		return ircmsg.Message{}, false
	}
	return got[len(got)-1], true
}

type meConfigOpts struct {
	Persistent     bool
	ChannelLength  int
	AutoreplayJoin int
	AllowRedact    bool
	BusyTimeout    string
}

// meConfig writes a task-specific Ergo config derived from the repository
// default.yaml and returns the server root, config path, listen address and
// SQLite history path.
func meConfig(t *testing.T, dir string, opts meConfigOpts) (root, conf, address, dbPath string) {
	t.Helper()
	root, err := filepath.Abs("..")
	if err != nil {
		t.Fatal(err)
	}
	raw, err := os.ReadFile(filepath.Join(root, "default.yaml"))
	if err != nil {
		t.Fatal(err)
	}
	var config map[interface{}]interface{}
	if err := yaml.Unmarshal(raw, &config); err != nil {
		t.Fatal(err)
	}
	section := func(parent map[interface{}]interface{}, key string) map[interface{}]interface{} {
		value, ok := parent[key].(map[interface{}]interface{})
		if !ok {
			t.Fatalf("missing config section %s", key)
		}
		return value
	}

	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	address = listener.Addr().String()
	if err := listener.Close(); err != nil {
		t.Fatal(err)
	}

	server := section(config, "server")
	server["listeners"] = map[interface{}]interface{}{address: nil}
	server["lookup-hostnames"] = false
	server["check-ident"] = false
	config["lock-file"] = ""
	config["logging"] = []interface{}{map[interface{}]interface{}{
		"method": "stderr", "type": "* -userinput -useroutput", "level": "info",
	}}

	datastore := section(config, "datastore")
	datastore["path"] = filepath.Join(dir, "accounts.db")
	sqlite := section(datastore, "sqlite")
	sqlite["enabled"] = opts.Persistent
	dbPath = filepath.Join(dir, "history.db")
	sqlite["database-path"] = dbPath
	if opts.BusyTimeout != "" {
		sqlite["busy-timeout"] = opts.BusyTimeout
	}

	history := section(config, "history")
	history["enabled"] = true
	if opts.ChannelLength > 0 {
		history["channel-length"] = opts.ChannelLength
	}
	history["autoreplay-on-join"] = opts.AutoreplayJoin
	// fixed-size rings make ring eviction deterministic in the eviction test
	history["autoresize-window"] = "0"
	section(history, "restrictions")["query-cutoff"] = "none"
	persistence := section(history, "persistent")
	persistence["enabled"] = opts.Persistent
	persistence["unregistered-channels"] = opts.Persistent
	retention := section(history, "retention")
	if opts.AllowRedact {
		retention["allow-individual-delete"] = true
	}

	accounts := section(config, "accounts")
	if reg, ok := accounts["registration"].(map[interface{}]interface{}); ok {
		if throttle, ok := reg["throttling"].(map[interface{}]interface{}); ok {
			throttle["enabled"] = false
		}
	}
	if login, ok := accounts["login-throttling"].(map[interface{}]interface{}); ok {
		login["enabled"] = false
	}
	if lag, ok := config["fakelag"].(map[interface{}]interface{}); ok {
		lag["enabled"] = false
	}

	raw, err = yaml.Marshal(config)
	if err != nil {
		t.Fatal(err)
	}
	conf = filepath.Join(dir, "ircd.yaml")
	if err := os.WriteFile(conf, raw, 0600); err != nil {
		t.Fatal(err)
	}
	return root, conf, address, dbPath
}

// meStart boots the production server binary for the test config.
func meStart(t *testing.T, root, conf, address string, initialize bool) func() {
	t.Helper()
	return authorStart(t, root, conf, address, initialize)
}

// meCheckTags asserts the revision/edited-at tags on an edit event or a
// replayed edited PRIVMSG.
func meCheckEditTags(c *taskcheck.C, m ircmsg.Message, wantRevision string, context string) {
	hasRev, rev := meTag(m, meRevisionTag)
	c.Check(hasRev && rev == wantRevision, "%s: revision tag=%q present=%v want %s (line=%v)", context, rev, hasRev, wantRevision, m)
	hasAt, editedAt := meTag(m, meEditedAtTag)
	c.Check(hasAt && editedAt != "", "%s: edited-at tag present=%v value=%q", context, hasAt, editedAt)
	if hasAt && editedAt != "" {
		parsed, err := time.Parse(time.RFC3339Nano, editedAt)
		c.Check(err == nil && !parsed.IsZero() && parsed.Location().String() == "UTC",
			"%s: edited-at %q is UTC RFC3339Nano (err=%v)", context, editedAt, err)
	}
}

func meCheckNoEditTags(c *taskcheck.C, m ircmsg.Message, context string) {
	hasRev, _ := meTag(m, meRevisionTag)
	hasAt, _ := meTag(m, meEditedAtTag)
	c.Check(!hasRev && !hasAt, "%s: must not carry edit tags (rev=%v at=%v)", context, hasRev, hasAt)
}

func mePrivmsgTextCount(msgs []ircmsg.Message, ch, text string) int {
	count := 0
	for _, m := range msgs {
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[0] == ch && m.Params[1] == text {
			count++
		}
	}
	return count
}

// TestEditLive exercises the live protocol against a real server: capability
// negotiation mixing, account ownership/switching, parameter and permission
// failures, the successful broadcast fan-out (including the originator and
// sessions without message-tags), and edit/REDACT ordering.
func TestEditLive(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		meRunLive(t, c)
	})
}

func meRunLive(t *testing.T, c *taskcheck.C) {
	dir := t.TempDir()
	root, conf, address, _ := meConfig(t, dir, meConfigOpts{AllowRedact: true, ChannelLength: 64})
	stop := meStart(t, root, conf, address, true)
	defer stop()

	const pass = "EditLive-Pass-2026"
	const room = "#live"

	alice := meDial(t, address, "alice", "alice", meFullCaps, nil)
	alice.registerAccount("alice", pass)
	bob := meDial(t, address, "bob", "bob", meFullCaps, nil)
	bob.registerAccount("bob", pass)
	carol := meDial(t, address, "carol", "carol", meFullCaps, nil)
	carol.registerAccount("carol", pass)
	// message-tags + chathistory but NOT the edit capability
	tagsOnly := meDial(t, address, "tagsonly", "tagsonly", meHistCaps, nil)
	// the edit capability but NOT message-tags
	editNoTags := meDial(t, address, "editnotags", "editnotags", []string{meCapEdit}, nil)
	// no capabilities negotiated at all
	plain := meDial(t, address, "plainpeer", "plainpeer", nil, nil)
	// logged-out session with the full edit-capable set
	anonCap := meDial(t, address, "anoncap", "anoncap", meEditCaps, nil)
	// long nick/user so the PRIVMSG line-length budget overlaps the MSGEDIT frame
	lenCheck := meDial(t, address, "lengthchecker0001", "u", meFullCaps, nil)
	lenCheck.registerAccount("lengthchecker0001", pass)

	alice.join(room)
	for _, p := range []*mePeer{bob, carol, tagsOnly, editNoTags, plain, anonCap, lenCheck} {
		p.join(room)
	}

	// The original message; capture its identity from bob's live delivery.
	alice.send("PRIVMSG " + room + " :live-original-text")
	orig := bob.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "live-original-text"
	})
	origMsg := orig[len(orig)-1]
	hasID, msgID := meTag(origMsg, "msgid")
	hasStamp, stamp := meTag(origMsg, "time")
	c.Check(hasID && msgID != "", "live original carries msgid tag: %v", origMsg)
	c.Check(hasStamp && stamp != "", "live original carries server-time tag")
	c.Check(strings.HasPrefix(origMsg.Source, "alice!"), "original author prefix preserved: %q", origMsg.Source)
	alice.sync()

	// ---- capability gate: every non-conforming session gets CAP_REQUIRED ----
	gateCases := []struct {
		name string
		p    *mePeer
	}{
		{"no caps", plain},
		{"message-tags without edit cap", tagsOnly},
		{"edit cap without message-tags", editNoTags},
	}
	for _, tc := range gateCases {
		tc.p.send(fmt.Sprintf("MSGEDIT %s %s 0 :should-be-rejected", room, msgID))
		fm, ok := meWaitFail(tc.p, "CAP_REQUIRED", msgID)
		c.Check(ok, "%s: CAP_REQUIRED reply", tc.name)
		if ok {
			c.Check(len(fm.Params) >= 5 && fm.Params[0] == msgEditCommand && fm.Params[1] == "CAP_REQUIRED",
				"%s: unified FAIL shape: %v", tc.name, fm)
		}
		tc.p.sync()
	}
	for _, p := range []*mePeer{alice, bob, carol, tagsOnly, editNoTags, plain, anonCap, lenCheck} {
		p.sync()
		c.Check(len(meEditEvents(p.snapshot(), msgID)) == 0,
			"%s: cap-gated attempts produced no MSGEDIT event", p.nick)
	}

	// ---- parameter validation: INVALID_PARAMS, no state change, no broadcast ----
	invalidLines := []string{
		fmt.Sprintf("MSGEDIT %s %s", room, msgID),                             // missing text/revision
		fmt.Sprintf("MSGEDIT %s %s notanint :bad-revision", room, msgID),      // non-numeric revision
		fmt.Sprintf("MSGEDIT %s %s -1 :negative-revision", room, msgID),       // negative revision
		fmt.Sprintf("MSGEDIT %s %s 0 :", room, msgID),                         // empty body
		fmt.Sprintf("MSGEDIT %s %s 0 :\x01ACTION does-ctcp\x01", room, msgID), // CTCP ACTION body
		fmt.Sprintf("MSGEDIT %s %s 0 :\x01PING ctcp-token\x01", room, msgID),  // CTCP body
		fmt.Sprintf("MSGEDIT @%s %s 0 :status-prefixed-target", room, msgID),  // status-prefixed target
		fmt.Sprintf("MSGEDIT bob %s 0 :non-channel-target", msgID),            // non-channel target
	}
	for _, line := range invalidLines {
		alice.send(line)
		_, ok := meWaitFail(alice, "INVALID_PARAMS", msgID)
		c.Check(ok, "INVALID_PARAMS for line %q", line)
	}
	// Overlong replacement must fail the original PRIVMSG line-length check.
	// lengthchecker0001!u@127.0.0.1 is a 29-byte nickmask and #live is 5 bytes;
	// validateLineLen's PRIVMSG budget allows at most
	// 512 - 7 (fixed framing/CRLF) - 29 (source) - 7 ("PRIVMSG") - 5 (target) = 464
	// payload bytes, so 465 is rejected. The MSGEDIT frame itself is
	// 44 fixed bytes + 465 = 509 non-tag bytes, below the 510-byte client
	// parse cutoff, so the command reaches the handler instead of 417.
	longText := strings.Repeat("z", 465)
	lenCheck.send(fmt.Sprintf("MSGEDIT %s %s 0 :%s", room, msgID, longText))
	_, ok := meWaitFail(lenCheck, "INVALID_PARAMS", msgID)
	c.Check(ok, "overlong replacement fails the original line-length check")
	for _, p := range []*mePeer{alice, bob, carol, lenCheck} {
		p.sync()
		c.Check(len(meEditEvents(p.snapshot(), msgID)) == 0, "invalid attempts broadcast nothing to %s", p.nick)
	}

	// ---- authorization: other account and anonymous sessions ----
	carol.send(fmt.Sprintf("MSGEDIT %s %s 0 :carol-hijack", room, msgID))
	_, ok = meWaitFail(carol, "FORBIDDEN", msgID)
	c.Check(ok, "different logged-in account gets FORBIDDEN")
	anonCap.send(fmt.Sprintf("MSGEDIT %s %s 0 :anonymous-edit", room, msgID))
	_, ok = meWaitFail(anonCap, "FORBIDDEN", msgID)
	c.Check(ok, "anonymous session gets FORBIDDEN")
	for _, p := range []*mePeer{alice, bob, carol, anonCap} {
		p.sync()
		c.Check(len(meEditEvents(p.snapshot(), msgID)) == 0, "forbidden attempts broadcast nothing to %s", p.nick)
	}

	// ---- editor has left the channel ----
	const leftRoom = "#leftroom"
	alice.join(leftRoom)
	bob.join(leftRoom)
	alice.send("PRIVMSG " + leftRoom + " :left-body")
	// alice does not negotiate echo-message, so capture the msgid from bob (a recipient)
	leftGot := bob.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "left-body"
	})
	_, leftID := meTag(leftGot[len(leftGot)-1], "msgid")
	alice.send("PART " + leftRoom)
	alice.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PART" && strings.Contains(strings.Join(m.Params, " "), leftRoom)
	})
	alice.sync()
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :after-part", leftRoom, leftID))
	_, ok = meWaitFail(alice, "FORBIDDEN", leftID)
	c.Check(ok, "editor who left the channel gets FORBIDDEN")
	bob.sync()
	c.Check(len(meEditEvents(bob.snapshot(), leftID)) == 0, "left-channel edit is not broadcast")

	// ---- moderated channel: unprivileged member cannot speak ----
	const modRoom = "#modroom"
	alice.join(modRoom)
	carol.join(modRoom)
	carol.send("PRIVMSG " + modRoom + " :carol-mod-msg")
	modGot := alice.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "carol-mod-msg"
	})
	_, modID := meTag(modGot[len(modGot)-1], "msgid")
	alice.send("MODE " + modRoom + " +m")
	alice.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "MODE" && len(m.Params) >= 2 && m.Params[0] == modRoom && strings.Contains(m.Params[1], "+m")
	})
	alice.sync()
	carol.sync()
	carol.send(fmt.Sprintf("MSGEDIT %s %s 0 :carol-edit-under-m", modRoom, modID))
	_, ok = meWaitFail(carol, "FORBIDDEN", modID)
	c.Check(ok, "unvoiced member in +m channel is refused (speak check)")

	// ---- successful first edit: fan-out to every negotiated session ----
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :live-edited-v1", room, msgID))
	evAlice, ok := meWaitEditEvent(alice, msgID, "1")
	c.Check(ok, "originating session receives its own MSGEDIT rev1 despite no echo-message cap")
	if ok {
		c.Check(len(evAlice.Params) == 4 && evAlice.Params[0] == room && evAlice.Params[1] == msgID &&
			evAlice.Params[2] == "1" && evAlice.Params[3] == "live-edited-v1", "rev1 event parameters: %v", evAlice)
		c.Check(strings.HasPrefix(evAlice.Source, "alice!"), "edit event carries editor nickmask source: %q", evAlice.Source)
		meCheckEditTags(c, evAlice, "1", "live rev1 on originator")
	}

	// every edit-cap session receives exactly one rev1 event with tags when tags are negotiated
	taggedReceivers := []*mePeer{bob, carol, anonCap, lenCheck}
	for _, p := range taggedReceivers {
		ev, got := meWaitEditEvent(p, msgID, "1")
		c.Check(got, "%s receives MSGEDIT rev1", p.nick)
		if got {
			c.Check(ev.Params[3] == "live-edited-v1", "%s rev1 body", p.nick)
			meCheckEditTags(c, ev, "1", "live rev1 on "+p.nick)
		}
	}
	// edit-cap without message-tags still gets the command line (revision is positional) but no tags
	evNoTags, got := meWaitEditEvent(editNoTags, msgID, "1")
	c.Check(got && evNoTags.Params[3] == "live-edited-v1", "edit-only session receives MSGEDIT without tags cap")
	if got {
		meCheckNoEditTags(c, evNoTags, "edit-only recipient")
	}
	// non-edit sessions receive nothing
	for _, p := range []*mePeer{tagsOnly, plain} {
		p.sync()
		rev1 := 0
		for _, e := range meEditEvents(p.snapshot(), msgID) {
			if e.Params[2] == "1" {
				rev1++
			}
		}
		c.Check(rev1 == 0, "%s receives no MSGEDIT event", p.nick)
	}
	// no duplicate PRIVMSG is ever synthesized for the edit
	for _, p := range []*mePeer{bob, carol, tagsOnly, editNoTags, plain, anonCap, lenCheck} {
		p.sync()
		c.Check(mePrivmsgTextCount(p.snapshot(), room, "live-original-text") == 1,
			"%s has exactly one original PRIVMSG (no duplicate on edit)", p.nick)
	}
	c.Check(mePrivmsgTextCount(alice.snapshot(), room, "live-original-text") == 0,
		"originator without echo-message saw no self PRIVMSG echo")

	// ---- stale expected revision conflicts and reports the current one ----
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :stale-expected-zero", room, msgID))
	fm, ok := meWaitFail(alice, "REVISION_MISMATCH", msgID)
	c.Check(ok, "stale expected revision 0 after rev1 -> REVISION_MISMATCH")
	if ok {
		desc := fm.Params[len(fm.Params)-1]
		c.Check(strings.Contains(desc, "1"), "conflict description contains current revision 1: %q", desc)
	}
	for _, p := range []*mePeer{alice, bob, carol} {
		p.sync()
		c.Check(mePrivmsgTextCount(p.snapshot(), room, "stale-expected-zero") == 0,
			"failed conflict edit never published text to %s", p.nick)
	}

	// ---- second successful edit advances to revision 2 ----
	alice.send(fmt.Sprintf("MSGEDIT %s %s 1 :live-edited-v2", room, msgID))
	ev2, ok := meWaitEditEvent(alice, msgID, "2")
	c.Check(ok && ev2.Params[3] == "live-edited-v2", "second edit succeeds as revision 2")
	if ok {
		meCheckEditTags(c, ev2, "2", "live rev2 on originator")
	}
	for _, p := range taggedReceivers {
		ev, got := meWaitEditEvent(p, msgID, "2")
		c.Check(got && ev.Params[3] == "live-edited-v2", "%s receives rev2", p.nick)
		if got {
			meCheckEditTags(c, ev, "2", "live rev2 on "+p.nick)
		}
	}
	_, got = meWaitEditEvent(editNoTags, msgID, "2")
	c.Check(got, "edit-only session receives rev2")
	// another account still cannot edit at the new revision
	bob.send(fmt.Sprintf("MSGEDIT %s %s 2 :bob-at-rev2", room, msgID))
	_, ok = meWaitFail(bob, "FORBIDDEN", msgID)
	c.Check(ok, "non-owner is FORBIDDEN even at current revision")

	// ---- ordered edit then REDACT, with a late edit refused ----
	const ilRoom = "#interleave"
	watch := meDial(t, address, "watch", "watch", meFullCaps, nil)
	alice.join(ilRoom)
	watch.join(ilRoom)
	bob.join(ilRoom)
	alice.send("PRIVMSG " + ilRoom + " :interleave-a")
	ia := watch.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "interleave-a"
	})
	_, idA := meTag(ia[len(ia)-1], "msgid")
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :interleave-a1", ilRoom, idA))
	_, ok = meWaitEditEvent(watch, idA, "1")
	c.Check(ok, "watch sees edit before redact setup")
	alice.sync()
	alice.send("REDACT " + ilRoom + " " + idA)
	watch.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "REDACT" && len(m.Params) >= 2 && m.Params[1] == idA
	})
	alice.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "REDACT" && len(m.Params) >= 2 && m.Params[1] == idA
	})
	watch.sync()
	snap := watch.snapshot()
	idxEdit, idxRedact := -1, -1
	for i, m := range snap {
		if m.Command == msgEditCommand && len(m.Params) >= 2 && m.Params[1] == idA && idxEdit < 0 {
			idxEdit = i
		}
		if m.Command == "REDACT" && len(m.Params) >= 2 && m.Params[1] == idA && idxRedact < 0 {
			idxRedact = i
		}
	}
	c.Check(idxEdit >= 0 && idxRedact > idxEdit, "receiver order is MSGEDIT then REDACT (edit=%d redact=%d)", idxEdit, idxRedact)
	alice.send(fmt.Sprintf("MSGEDIT %s %s 1 :late-after-redact", ilRoom, idA))
	_, ok = meWaitFail(alice, "UNKNOWN_MSGID", idA)
	c.Check(ok, "redacted record cannot be edited (UNKNOWN_MSGID)")
	watch.sync()
	evsA := meEditEvents(watch.snapshot(), idA)
	c.Check(len(evsA) == 1 && evsA[0].Params[2] == "1", "no late edit event after REDACT")

	// ---- barrier-synchronized race between REDACT and MSGEDIT ----
	meRunRedactEditRace(t, c, address, pass)
}

// meRunRedactEditRace starts two extra sessions of the owner account and
// releases a REDACT and a MSGEDIT simultaneously via a channel barrier. The
// per-channel ordering lock must make the outcome linearizable: a session
// supporting both extensions can only observe [REDACT] or [MSGEDIT, REDACT].
func meRunRedactEditRace(t *testing.T, c *taskcheck.C, address, pass string) {
	const raceRoom = "#interleave-race"
	owner := meDial(t, address, "alice", "alice", meFullCaps, &meAuth{account: "alice", password: pass})
	watch := meDial(t, address, "watchrace", "watchrace", meFullCaps, nil)
	redactor := meDial(t, address, "alice", "alice", meFullCaps, &meAuth{account: "alice", password: pass})
	editor := meDial(t, address, "alice", "alice", meFullCaps, &meAuth{account: "alice", password: pass})
	owner.join(raceRoom)
	watch.join(raceRoom)
	redactor.sync()
	editor.sync()

	owner.send("PRIVMSG " + raceRoom + " :race-b")
	rb := watch.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "race-b"
	})
	_, idB := meTag(rb[len(rb)-1], "msgid")
	owner.sync()
	watch.sync()

	start := make(chan struct{})
	ready := make(chan struct{}, 2)
	type raceOutcome struct {
		who      string
		editSeen bool
		failCode string
	}
	outcomes := make(chan raceOutcome, 2)
	go func() {
		ready <- struct{}{}
		<-start
		redactor.send("REDACT " + raceRoom + " " + idB)
		_, ok := redactor.tryExpect(8*time.Second, func(m ircmsg.Message) bool {
			return m.Command == "REDACT" && len(m.Params) >= 2 && m.Params[1] == idB
		})
		outcomes <- raceOutcome{who: "redactor", editSeen: ok}
	}()
	go func() {
		ready <- struct{}{}
		<-start
		editor.send(fmt.Sprintf("MSGEDIT %s %s 0 :race-edit", raceRoom, idB))
		got, ok := editor.tryExpect(8*time.Second, func(m ircmsg.Message) bool {
			if m.Command == msgEditCommand && len(m.Params) >= 4 && m.Params[1] == idB && m.Params[2] == "1" {
				return true
			}
			if code, isFail := meFailCode(m); isFail && code == "UNKNOWN_MSGID" && meFailMsgid(m) == idB {
				return true
			}
			return false
		})
		code := ""
		for _, m := range got {
			if c, isFail := meFailCode(m); isFail && c == "UNKNOWN_MSGID" {
				code = c
			}
		}
		outcomes <- raceOutcome{who: "editor", editSeen: ok, failCode: code}
	}()
	<-ready
	<-ready
	close(start)
	oR := <-outcomes
	oE := <-outcomes
	c.Check(oR.editSeen, "race REDACT was delivered to the redacting session")
	c.Check(oE.editSeen, "race editor reached a terminal outcome (edit event or UNKNOWN_MSGID)")

	for _, p := range []*mePeer{watch, redactor, editor, owner} {
		p.sync()
	}

	// The observer's event sequence for idB must never be REDACT then MSGEDIT.
	snap := watch.snapshot()
	var sequence []string
	for _, m := range snap {
		if (m.Command == msgEditCommand || m.Command == "REDACT") && len(m.Params) >= 2 && m.Params[1] == idB {
			if m.Command == msgEditCommand {
				sequence = append(sequence, "EDIT-"+m.Params[2])
			} else {
				sequence = append(sequence, "REDACT")
			}
		}
	}
	valid := len(sequence) == 1 && sequence[0] == "REDACT" ||
		len(sequence) == 2 && sequence[0] == "EDIT-1" && sequence[1] == "REDACT"
	c.Check(valid, "edit/redact race observer order is linearizable: %v", sequence)

	hist := watch.chathistory("LATEST " + raceRoom + " * 50")
	c.Check(meHistoryMsg(hist, idB) == nil, "raced message is absent from history after REDACT")
}

// TestEditHistory covers CHATHISTORY LATEST/BEFORE/AFTER/AROUND and join
// replay before/after edits, identity preservation, revision tags, ring
// eviction, and the SQLite legacy-record/reopen/write-failure paths.
func TestEditHistory(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		meRunHistoryQueries(t, c)
		meRunRingEviction(t, c)
		meRunSQLitePersistence(t, c)
		meRunSQLiteWriteFailure(t, c)
	})
}

func meRunHistoryQueries(t *testing.T, c *taskcheck.C) {
	dir := t.TempDir()
	root, conf, address, _ := meConfig(t, dir, meConfigOpts{ChannelLength: 64, AutoreplayJoin: 50})
	stop := meStart(t, root, conf, address, true)
	defer stop()

	const room = "#hist"
	alice := meDial(t, address, "histalice", "histalice", meEditCaps, nil)
	alice.registerAccount("histalice", "Hist-Pass-2026")
	bob := meDial(t, address, "histbob", "histbob", meEditCaps, nil)
	noEdit := meDial(t, address, "noedit", "noedit", meHistCaps, nil)
	alice.join(room)
	bob.join(room)
	noEdit.join(room)

	sendAndSync := func(text string) {
		alice.send("PRIVMSG " + room + " :" + text)
		bob.expect(8*time.Second, func(m ircmsg.Message) bool {
			return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == text
		})
		alice.sync()
	}

	sendAndSync("hist-zero")
	sendAndSync("hist-original-target")
	// Recover the target identity from bob's recorded stream (sendAndSync
	// already consumed its live delivery).
	var origMsg *ircmsg.Message
	bobSnap := bob.snapshot()
	for i := range bobSnap {
		m := bobSnap[i]
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hist-original-target" {
			mm := m
			origMsg = &mm
		}
	}
	c.Check(origMsg != nil, "captured original target message")
	if origMsg == nil {
		return
	}
	_, msgID := meTag(*origMsg, "msgid")
	_, stamp := meTag(*origMsg, "time")
	origSource := origMsg.Source
	sendAndSync("hist-after-one")
	sendAndSync("hist-after-two")

	// ---- baseline queries before the edit ----
	latestBefore := bob.chathistory("LATEST " + room + " * 100")
	beforeM := meHistoryMsg(latestBefore, msgID)
	c.Check(beforeM != nil && beforeM.Params[1] == "hist-original-target", "LATEST before edit returns original body")
	if beforeM != nil {
		meCheckNoEditTags(c, *beforeM, "pre-edit LATEST")
	}

	beforeCursor := bob.chathistory("BEFORE " + room + " msgid=" + msgID + " 50")
	c.Check(meHistoryMsg(beforeCursor, msgID) == nil, "BEFORE cursor still points at original position (anchor excluded)")
	hasZero := false
	for _, m := range beforeCursor {
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hist-zero" {
			hasZero = true
		}
	}
	c.Check(hasZero, "BEFORE returns earlier messages")

	afterCursor := bob.chathistory("AFTER " + room + " msgid=" + msgID + " 50")
	c.Check(meHistoryMsg(afterCursor, msgID) == nil, "AFTER cursor excludes the anchor")
	hasAfterTwo := false
	for _, m := range afterCursor {
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hist-after-two" {
			hasAfterTwo = true
		}
	}
	c.Check(hasAfterTwo, "AFTER returns later messages")

	aroundBefore := bob.chathistory("AROUND " + room + " msgid=" + msgID + " 20")
	c.Check(meHistoryMsg(aroundBefore, msgID) != nil, "AROUND includes the anchor before edit")

	// ---- perform the edit ----
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :hist-edited-FINAL", room, msgID))
	ev, ok := meWaitEditEvent(bob, msgID, "1")
	c.Check(ok && ev.Params[3] == "hist-edited-FINAL", "history scenario edit succeeds")
	meCheckEditTags(c, ev, "1", "history live edit event")
	alice.sync()
	bob.sync()
	noEdit.sync()
	c.Check(len(meEditEvents(noEdit.snapshot(), msgID)) == 0, "non-edit-cap session gets no edit event")

	// ---- queries after the edit: latest body, original identity, new tags ----
	latestAfter := bob.chathistory("LATEST " + room + " * 100")
	afterM := meHistoryMsg(latestAfter, msgID)
	c.Check(afterM != nil, "LATEST after edit still contains the same msgid")
	if afterM != nil {
		c.Check(afterM.Params[1] == "hist-edited-FINAL", "LATEST returns the edited body")
		_, idTag := meTag(*afterM, "msgid")
		_, timeTag := meTag(*afterM, "time")
		c.Check(idTag == msgID, "msgid preserved: %q", idTag)
		c.Check(timeTag == stamp, "send time preserved: live=%q replay=%q", stamp, timeTag)
		c.Check(afterM.Source == origSource, "author nickmask preserved: live=%q replay=%q", origSource, afterM.Source)
		if hasAcct, acct := meTag(*afterM, "account"); hasAcct {
			c.Check(acct == "histalice", "account tag preserved: %q", acct)
		}
		meCheckEditTags(c, *afterM, "1", "post-edit LATEST")
	}

	aroundAfter := bob.chathistory("AROUND " + room + " msgid=" + msgID + " 20")
	aroundM := meHistoryMsg(aroundAfter, msgID)
	c.Check(aroundM != nil && aroundM.Params[1] == "hist-edited-FINAL", "AROUND returns edited body at original cursor")
	if aroundM != nil {
		meCheckEditTags(c, *aroundM, "1", "post-edit AROUND")
	}

	beforeAfter := bob.chathistory("BEFORE " + room + " msgid=" + msgID + " 50")
	c.Check(meHistoryMsg(beforeAfter, msgID) == nil, "BEFORE after edit still anchors on original position")
	afterAfter := bob.chathistory("AFTER " + room + " msgid=" + msgID + " 50")
	c.Check(meHistoryMsg(afterAfter, msgID) == nil, "AFTER after edit still anchors on original position")
	hasAfterTwo2 := false
	for _, m := range afterAfter {
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hist-after-two" {
			hasAfterTwo2 = true
		}
	}
	c.Check(hasAfterTwo2, "AFTER still pages later messages after edit")

	// a session without the edit cap sees the new body but no edit tags
	noEditHist := noEdit.chathistory("LATEST " + room + " * 100")
	noEditM := meHistoryMsg(noEditHist, msgID)
	c.Check(noEditM != nil && noEditM.Params[1] == "hist-edited-FINAL", "non-edit-cap history sees latest body")
	if noEditM != nil {
		_, idTag := meTag(*noEditM, "msgid")
		c.Check(idTag == msgID, "non-edit-cap replay preserves msgid")
		meCheckNoEditTags(c, *noEditM, "non-edit-cap LATEST")
	}

	// ---- join-time history replay (autoreplay-on-join) returns latest body ----
	joiner := meDial(t, address, "histjoiner", "histjoiner", meJoinCaps, nil)
	joiner.join(room)
	joiner.sync()
	joinSnap := joiner.snapshot()
	joinM := meHistoryMsg(joinSnap, msgID)
	c.Check(joinM != nil && joinM.Params[1] == "hist-edited-FINAL", "join replay returns edited body")
	if joinM != nil {
		meCheckEditTags(c, *joinM, "1", "join replay revision tags")
	}
	// unedited messages in the join replay carry no edit tags
	joinZero := false
	for _, m := range joinSnap {
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hist-zero" {
			joinZero = true
			meCheckNoEditTags(c, m, "unedited message in join replay")
		}
	}
	c.Check(joinZero, "join replay included an unedited baseline message")
}

func meRunRingEviction(t *testing.T, c *taskcheck.C) {
	dir := t.TempDir()
	root, conf, address, _ := meConfig(t, dir, meConfigOpts{ChannelLength: 10})
	stop := meStart(t, root, conf, address, true)
	defer stop()

	const room = "#ring"
	alice := meDial(t, address, "ringalice", "ringalice", meEditCaps, nil)
	watcher := meDial(t, address, "ringwatch", "ringwatch", meEditCaps, nil)
	alice.join(room)
	watcher.join(room)

	alice.send("PRIVMSG " + room + " :ring-target")
	target := watcher.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "ring-target"
	})
	_, targetID := meTag(target[len(target)-1], "msgid")

	const spam = 60
	for i := 0; i < spam; i++ {
		alice.send(fmt.Sprintf("PRIVMSG %s :ring-spam-%02d", room, i))
	}
	watcher.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == fmt.Sprintf("ring-spam-%02d", spam-1)
	})
	alice.sync()
	watcher.sync()

	hist := watcher.chathistory("LATEST " + room + " * 100")
	c.Check(meHistoryMsg(hist, targetID) == nil, "evicted target is absent from ring history")

	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :revive-evicted", room, targetID))
	_, ok := meWaitFail(alice, "UNKNOWN_MSGID", targetID)
	c.Check(ok, "edit of ring-evicted record -> UNKNOWN_MSGID (cannot revive)")
	watcher.sync()
	c.Check(len(meEditEvents(watcher.snapshot(), targetID)) == 0, "evicted edit broadcasts nothing")

	// a recent (still resident) message remains editable
	lastHist := watcher.chathistory("LATEST " + room + " * 10")
	var recentID string
	for _, m := range lastHist {
		if m.Command == "PRIVMSG" && len(m.Params) == 2 && strings.HasPrefix(m.Params[1], "ring-spam-") {
			if ok, id := meTag(m, "msgid"); ok {
				recentID = id
			}
		}
	}
	c.Check(recentID != "", "found a resident recent message")
	if recentID != "" {
		alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :ring-recent-edited", room, recentID))
		ev, got := meWaitEditEvent(watcher, recentID, "1")
		c.Check(got && ev.Params[3] == "ring-recent-edited", "resident message after eviction window still edits")
	}
}

func meRunSQLitePersistence(t *testing.T, c *taskcheck.C) {
	dir := t.TempDir()
	root, conf, address, dbPath := meConfig(t, dir, meConfigOpts{Persistent: true, BusyTimeout: "2s", AllowRedact: true})
	stop := meStart(t, root, conf, address, true)

	const room = "#sq"
	const pass = "Sqlite-History-Pass-2026"
	alice := meDial(t, address, "sqalice", "sqalice", meFullCaps, nil)
	alice.registerAccount("sqalice", pass)
	bob := meDial(t, address, "sqbob", "sqbob", meEditCaps, nil)
	alice.join(room)
	bob.join(room)

	alice.send("PRIVMSG " + room + " :sqlite-original-body")
	orig := bob.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "sqlite-original-body"
	})
	origMsg := orig[len(orig)-1]
	_, msgID := meTag(origMsg, "msgid")
	_, stamp := meTag(origMsg, "time")
	alice.sync()
	bob.sync()

	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :sqlite-edited-v1", room, msgID))
	ev, ok := meWaitEditEvent(bob, msgID, "1")
	c.Check(ok && ev.Params[3] == "sqlite-edited-v1", "sqlite live edit commits")
	meCheckEditTags(c, ev, "1", "sqlite live edit")

	_ = alice.conn.Close()
	_ = bob.conn.Close()
	stop()

	// restart #1: committed body and revision survive
	stop = meStart(t, root, conf, address, false)
	carol := meDial(t, address, "sqcarol", "sqcarol", meEditCaps, nil)
	carol.join(room)
	hist := carol.chathistory("LATEST " + room + " * 50")
	m := meHistoryMsg(hist, msgID)
	c.Check(m != nil && m.Params[1] == "sqlite-edited-v1", "SQLite reopen preserves edited body")
	if m != nil {
		_, timeTag := meTag(*m, "time")
		c.Check(timeTag == stamp, "SQLite reopen preserves original timestamp")
		meCheckEditTags(c, *m, "1", "SQLite reopen preserves revision/edited-at")
	}
	_ = carol.conn.Close()
	stop()

	// simulate a legacy record (no edit fields) and restart #2
	meSQLiteStripEditFields(t, dbPath, msgID)
	stop = meStart(t, root, conf, address, false)
	dave := meDial(t, address, "sqdave", "sqdave", meEditCaps, nil)
	dave.join(room)
	hist = dave.chathistory("LATEST " + room + " * 50")
	m = meHistoryMsg(hist, msgID)
	c.Check(m != nil && m.Params[1] == "sqlite-edited-v1", "legacy SQLite record still returns stored body")
	if m != nil {
		meCheckNoEditTags(c, *m, "legacy record reads as revision 0")
	}
	dave.sync()

	// the owner logs back in and edits the legacy record from expected revision 0
	alice2 := meDial(t, address, "sqalice", "sqalice", meFullCaps, &meAuth{account: "sqalice", password: pass})
	eve := meDial(t, address, "sqeve", "sqeve", meEditCaps, nil)
	eve.join(room)
	alice2.join(room)
	alice2.send(fmt.Sprintf("MSGEDIT %s %s 0 :sqlite-legacy-reedit", room, msgID))
	ev2, ok := meWaitEditEvent(eve, msgID, "1")
	c.Check(ok && ev2.Params[3] == "sqlite-legacy-reedit", "legacy record is editable from revision 0")
	if ok {
		meCheckEditTags(c, ev2, "1", "legacy reedit event")
	}
	alice2.sync()
	eve.sync()
	dave.sync()
	_ = dave.conn.Close()
	_ = eve.conn.Close()
	_ = alice2.conn.Close()
	stop()

	// restart #3: the legacy-upgrade edit is persisted
	stop = meStart(t, root, conf, address, false)
	frank := meDial(t, address, "sqfrank", "sqfrank", meEditCaps, nil)
	frank.join(room)
	hist = frank.chathistory("LATEST " + room + " * 50")
	m = meHistoryMsg(hist, msgID)
	c.Check(m != nil && m.Params[1] == "sqlite-legacy-reedit", "final SQLite restart preserves legacy-reedit body")
	if m != nil {
		meCheckEditTags(c, *m, "1", "final SQLite restart revision tags")
	}
	frank.sync()
	_ = frank.conn.Close()
	stop()
}

func meRunSQLiteWriteFailure(t *testing.T, c *taskcheck.C) {
	dir := t.TempDir()
	root, conf, address, dbPath := meConfig(t, dir, meConfigOpts{Persistent: true, BusyTimeout: "200ms"})
	stop := meStart(t, root, conf, address, true)
	defer stop()

	const room = "#fault"
	const pass = "Fault-Pass-2026"
	alice := meDial(t, address, "faultalice", "faultalice", meFullCaps, nil)
	alice.registerAccount("faultalice", pass)
	bob := meDial(t, address, "faultbob", "faultbob", meEditCaps, nil)
	alice.join(room)
	bob.join(room)
	alice.send("PRIVMSG " + room + " :fault-original")
	orig := bob.expect(8*time.Second, func(m ircmsg.Message) bool {
		return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "fault-original"
	})
	_, msgID := meTag(orig[len(orig)-1], "msgid")
	alice.sync()
	bob.sync()

	// hold a write lock from the test process so the server's edit commit fails
	release := meSQLiteAcquireWriteLock(t, dbPath)
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :fault-edit", room, msgID))
	fm, ok := meWaitFail(alice, "STORAGE_ERROR", msgID)
	c.Check(ok, "SQLite write failure yields FAIL MSGEDIT STORAGE_ERROR")
	if ok {
		c.Check(fm.Params[1] == "STORAGE_ERROR" && meFailMsgid(fm) == msgID, "STORAGE_ERROR reply shape: %v", fm)
	}
	bob.sync()
	c.Check(len(meEditEvents(bob.snapshot(), msgID)) == 0, "failed storage edit is not broadcast")
	c.Check(mePrivmsgTextCount(bob.snapshot(), room, "fault-original") == 1, "failed edit leaves the original PRIVMSG intact")

	release()

	// the failed CAS did not advance the revision; the retry succeeds
	alice.send(fmt.Sprintf("MSGEDIT %s %s 0 :fault-edit-recovered", room, msgID))
	evBob, ok := meWaitEditEvent(bob, msgID, "1")
	c.Check(ok && evBob.Params[3] == "fault-edit-recovered", "edit succeeds after the storage fault clears")
	evAlice, ok := meWaitEditEvent(alice, msgID, "1")
	c.Check(ok && evAlice.Params[3] == "fault-edit-recovered", "originator receives recovered edit")
	bob.sync()
	rev1 := 0
	for _, e := range meEditEvents(bob.snapshot(), msgID) {
		if e.Params[2] == "1" && e.Params[3] == "fault-edit-recovered" {
			rev1++
		}
	}
	c.Check(rev1 == 1, "exactly one committed rev1 event after fault recovery")
}

// TestEditConflict runs two sessions of the same account against the same
// expected revision under a channel barrier: exactly one CAS succeeds, the
// loser gets REVISION_MISMATCH with the current revision, history and broadcast
// reflect the single winner, and a revision-correct retry then succeeds.
func TestEditConflict(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		dir := t.TempDir()
		root, conf, address, _ := meConfig(t, dir, meConfigOpts{AllowRedact: true, ChannelLength: 64})
		stop := meStart(t, root, conf, address, true)
		defer stop()

		const room = "#conflict"
		const pass = "Conflict-Pass-2026"
		owner := meDial(t, address, "confalice", "confalice", meFullCaps, nil)
		owner.registerAccount("confalice", pass)
		wit := meDial(t, address, "confwit", "confwit", meFullCaps, nil)
		wit.join(room)
		owner.join(room)
		owner.send("PRIVMSG " + room + " :conflict-original")
		co := wit.expect(8*time.Second, func(m ircmsg.Message) bool {
			return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "conflict-original"
		})
		_, msgID := meTag(co[len(co)-1], "msgid")
		owner.sync()
		wit.sync()

		// two independent sessions attached to the same logged-in account
		a1 := meDial(t, address, "confalice", "confalice", meFullCaps, &meAuth{account: "confalice", password: pass})
		a2 := meDial(t, address, "confalice", "confalice", meFullCaps, &meAuth{account: "confalice", password: pass})
		a1.sync()
		a2.sync()

		start := make(chan struct{})
		ready := make(chan struct{}, 2)
		settled := make(chan bool, 2)
		race := func(p *mePeer, text string) {
			ready <- struct{}{}
			<-start
			p.send(fmt.Sprintf("MSGEDIT %s %s 0 :%s", room, msgID, text))
			_, ok := p.tryExpect(8*time.Second, func(m ircmsg.Message) bool {
				return m.Command == msgEditCommand && len(m.Params) >= 4 && m.Params[1] == msgID && m.Params[2] == "1"
			})
			settled <- ok
		}
		go race(a1, "conflict-winner-A")
		go race(a2, "conflict-winner-B")
		<-ready
		<-ready
		close(start)
		s1 := <-settled
		s2 := <-settled
		c.Check(s1 && s2, "both competitors reach the unique rev1 broadcast")

		for _, p := range []*mePeer{a1, a2, owner, wit} {
			p.sync()
		}

		// every edit-cap session sees exactly one rev1 event
		var winnerText string
		for _, p := range []*mePeer{owner, a1, a2, wit} {
			rev1 := 0
			for _, e := range meEditEvents(p.snapshot(), msgID) {
				if e.Params[2] == "1" {
					rev1++
					if winnerText == "" {
						winnerText = e.Params[3]
					}
					c.Check(e.Params[3] == winnerText || winnerText == "", "%s rev1 body consistent", p.nick)
				}
			}
			c.Check(rev1 == 1, "%s received exactly one rev1 event (got %d)", p.nick, rev1)
		}
		c.Check(winnerText == "conflict-winner-A" || winnerText == "conflict-winner-B",
			"winning body is one of the competing texts: %q", winnerText)

		// exactly one competitor receives REVISION_MISMATCH naming current revision 1
		var loser *mePeer
		mismatches := 0
		for _, p := range []*mePeer{a1, a2} {
			for _, m := range p.snapshot() {
				if code, ok := meFailCode(m); ok && code == "REVISION_MISMATCH" && meFailMsgid(m) == msgID {
					mismatches++
					desc := m.Params[len(m.Params)-1]
					c.Check(strings.Contains(desc, "1"), "conflict description includes current revision 1: %q", desc)
					loser = p
				}
			}
		}
		c.Check(mismatches == 1, "exactly one same-revision competitor loses (mismatches=%d)", mismatches)
		c.Check(loser != nil, "identified the losing session")

		// the witness history and tags match the single winner
		hist := wit.chathistory("LATEST " + room + " * 50")
		hm := meHistoryMsg(hist, msgID)
		c.Check(hm != nil && hm.Params[1] == winnerText, "history stores the winning body")
		if hm != nil {
			meCheckEditTags(c, *hm, "1", "conflict history winner")
		}

		// the loser retries with the reported current revision and succeeds
		if loser != nil {
			loser.send(fmt.Sprintf("MSGEDIT %s %s 1 :conflict-retry-rev2", room, msgID))
			ev2, ok := meWaitEditEvent(wit, msgID, "2")
			c.Check(ok && ev2.Params[3] == "conflict-retry-rev2", "loser retry with revision 1 succeeds as rev2")
			_, ok = meWaitEditEvent(loser, msgID, "2")
			c.Check(ok, "loser session receives its rev2 broadcast")
			for _, p := range []*mePeer{owner, a1, a2, wit} {
				p.sync()
				rev2 := 0
				for _, e := range meEditEvents(p.snapshot(), msgID) {
					if e.Params[2] == "2" {
						rev2++
					}
				}
				c.Check(rev2 == 1, "%s received exactly one rev2 event (got %d)", p.nick, rev2)
			}

			// a stale expected revision after rev2 reports the new current revision
			a1.send(fmt.Sprintf("MSGEDIT %s %s 1 :stale-after-rev2", room, msgID))
			fm, ok := meWaitFail(a1, "REVISION_MISMATCH", msgID)
			c.Check(ok, "stale expected 1 after rev2 -> REVISION_MISMATCH")
			if ok {
				desc := fm.Params[len(fm.Params)-1]
				c.Check(strings.Contains(desc, "2"), "second conflict description includes current revision 2: %q", desc)
			}
		}
	})
}
