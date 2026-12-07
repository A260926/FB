package irc

import (
	"bufio"
	"fmt"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/ergochat/irc-go/ircmsg"
	"gopkg.in/yaml.v2"
)

// The fixture only launches the original executable and acts as an IRC peer.
// It contains no message-edit storage or command implementation.
func authorConfig(t *testing.T, dir string, persistent bool) (root, conf, address string) {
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
	config["logging"] = []interface{}{map[interface{}]interface{}{"method": "stderr", "type": "* -userinput -useroutput", "level": "debug"}}
	section(config, "datastore")["path"] = filepath.Join(dir, "accounts.db")
	sqlite := section(section(config, "datastore"), "sqlite")
	sqlite["enabled"] = persistent
	sqlite["database-path"] = filepath.Join(dir, "history.db")
	history := section(config, "history")
	history["enabled"] = true
	history["channel-length"] = 32
	history["autoreplay-on-join"] = 0
	section(history, "restrictions")["query-cutoff"] = "none"
	persistence := section(history, "persistent")
	persistence["enabled"] = persistent
	persistence["unregistered-channels"] = persistent
	if lag, ok := config["fakelag"].(map[interface{}]interface{}); ok {
		lag["enabled"] = false
	}
	raw, err = yaml.Marshal(config)
	if err != nil {
		t.Fatal(err)
	}
	conf = filepath.Join(dir, "ircd.yaml")
	if err = os.WriteFile(conf, raw, 0600); err != nil {
		t.Fatal(err)
	}
	return
}

func authorStart(t *testing.T, root, conf, address string, initialize bool) func() {
	t.Helper()
	binary := os.Getenv("TASK_ERGO_BINARY")
	if binary == "" {
		t.Fatal("TASK_ERGO_BINARY missing: use task_support/run.sh")
	}
	if initialize {
		out, err := exec.Command(binary, "initdb", "--conf", conf).CombinedOutput()
		if err != nil {
			t.Fatalf("initdb: %v\n%s", err, out)
		}
	}
	logfile, err := os.CreateTemp(filepath.Dir(conf), "server-*.log")
	if err != nil {
		t.Fatal(err)
	}
	cmd := exec.Command(binary, "run", "--conf", conf)
	cmd.Dir = root
	cmd.Stdout = logfile
	cmd.Stderr = logfile
	if err = cmd.Start(); err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- cmd.Wait() }()
	var once sync.Once
	stop := func() {
		once.Do(func() {
			_ = cmd.Process.Signal(os.Interrupt)
			select {
			case <-done:
			case <-time.After(8 * time.Second):
				_ = cmd.Process.Kill()
				<-done
				t.Error("server did not stop")
			}
			_ = logfile.Close()
		})
	}
	t.Cleanup(stop)
	deadline := time.NewTimer(8 * time.Second)
	defer deadline.Stop()
	ticker := time.NewTicker(10 * time.Millisecond)
	defer ticker.Stop()
	for {
		conn, err := net.DialTimeout("tcp", address, 50*time.Millisecond)
		if err == nil {
			_ = conn.Close()
			return stop
		}
		select {
		case err := <-done:
			once.Do(func() { _ = logfile.Close() })
			raw, _ := os.ReadFile(logfile.Name())
			t.Fatalf("server exited: %v\n%s", err, raw)
		case <-deadline.C:
			raw, _ := os.ReadFile(logfile.Name())
			t.Fatalf("listen deadline\n%s", raw)
		case <-ticker.C:
		}
	}
}

type authorPeer struct {
	t     *testing.T
	conn  net.Conn
	input *bufio.Reader
}

func authorDial(t *testing.T, address, nick string) *authorPeer {
	t.Helper()
	conn, err := net.Dial("tcp", address)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = conn.Close() })
	peer := &authorPeer{t, conn, bufio.NewReader(conn)}
	peer.send("CAP LS 302")
	peer.send("NICK " + nick)
	peer.send("USER " + nick + " 0 * :baseline peer")
	peer.send("CAP REQ :message-tags server-time batch draft/chathistory")
	peer.send("CAP END")
	peer.until(func(m ircmsg.Message) bool { return m.Command == "001" })
	return peer
}
func (p *authorPeer) send(line string) {
	p.t.Helper()
	_ = p.conn.SetWriteDeadline(time.Now().Add(5 * time.Second))
	if _, err := fmt.Fprintf(p.conn, "%s\r\n", line); err != nil {
		p.t.Fatal(err)
	}
}
func (p *authorPeer) until(match func(ircmsg.Message) bool) []ircmsg.Message {
	p.t.Helper()
	_ = p.conn.SetReadDeadline(time.Now().Add(8 * time.Second))
	var result []ircmsg.Message
	for i := 0; i < 300; i++ {
		line, err := p.input.ReadString('\n')
		if err != nil {
			p.t.Fatalf("IRC read: %v after %d messages", err, len(result))
		}
		m, err := ircmsg.ParseLine(strings.TrimRight(line, "\r\n"))
		if err != nil {
			p.t.Fatal(err)
		}
		if m.Command == "PING" {
			p.send("PONG :" + m.Params[len(m.Params)-1])
			continue
		}
		result = append(result, m)
		if match(m) {
			return result
		}
	}
	p.t.Fatal("IRC message bound exceeded")
	return nil
}
func (p *authorPeer) barrier() {
	p.send("PING :sync-barrier")
	p.until(func(m ircmsg.Message) bool {
		return m.Command == "PONG" && m.Params[len(m.Params)-1] == "sync-barrier"
	})
}
func (p *authorPeer) join() {
	p.send("JOIN #editroom")
	p.until(func(m ircmsg.Message) bool { return m.Command == "366" })
	p.barrier()
}
func (p *authorPeer) history() []ircmsg.Message {
	p.send("CHATHISTORY LATEST #editroom * 50")
	return p.until(func(m ircmsg.Message) bool {
		return m.Command == "BATCH" && len(m.Params) > 0 && strings.HasPrefix(m.Params[0], "-")
	})
}

func TestChatHistory(t *testing.T) {
	for _, persistent := range []bool{false, true} {
		name := "ephemeral"
		if persistent {
			name = "sqlite-reopen"
		}
		t.Run(name, func(t *testing.T) {
			root, conf, address := authorConfig(t, t.TempDir(), persistent)
			stop := authorStart(t, root, conf, address, true)
			alice := authorDial(t, address, "alice")
			bob := authorDial(t, address, "bob")
			alice.join()
			bob.join()
			alice.send("PRIVMSG #editroom :hello-original")
			messages := bob.until(func(m ircmsg.Message) bool {
				return m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hello-original"
			})
			live := messages[len(messages)-1]
			_, id := live.GetTag("msgid")
			_, stamp := live.GetTag("time")
			if id == "" || stamp == "" {
				t.Fatal("missing live history identity")
			}
			if _, err := time.Parse(time.RFC3339Nano, stamp); err != nil {
				t.Fatal(err)
			}
			alice.barrier()
			bob.send("MSGEDIT #editroom " + id + " 0 :cannot-edit-without-cap")
			negative := bob.until(func(m ircmsg.Message) bool { return m.Command == "421" || m.Command == "FAIL" })
			last := negative[len(negative)-1]
			if last.Command == "421" {
				if len(last.Params) < 2 || last.Params[1] != "MSGEDIT" {
					t.Fatalf("unexpected unsupported response: %#v", last)
				}
				t.Log("CURRENT_GAP MSGEDIT is unknown to original production command loop")
			} else if len(last.Params) < 2 || last.Params[0] != "MSGEDIT" || last.Params[1] != "CAP_REQUIRED" {
				t.Fatalf("capability gate response: %#v", last)
			}
			check := func(peer *authorPeer) {
				t.Helper()
				found := 0
				for _, m := range peer.history() {
					if m.Command == "PRIVMSG" && len(m.Params) == 2 && m.Params[1] == "hello-original" {
						_, gotID := m.GetTag("msgid")
						_, gotTime := m.GetTag("time")
						if gotID != id || gotTime != stamp || !strings.HasPrefix(m.Source, "alice!") {
							t.Fatalf("replay identity changed: %#v", m)
						}
						found++
					}
				}
				if found != 1 {
					t.Fatalf("history original count %d", found)
				}
			}
			check(bob)
			t.Log("BASELINE_CHAT_HISTORY", name, "original text/msgid/time/author preserved")
			if persistent {
				_ = alice.conn.Close()
				_ = bob.conn.Close()
				stop()
				// The stopped TCP listener releases the port; no socket file exists.
				stop = authorStart(t, root, conf, address, false)
				defer stop()
				carol := authorDial(t, address, "carol")
				carol.join()
				check(carol)
				t.Log("BASELINE_SQLITE_REOPEN original message retained")
			}
		})
	}
}
