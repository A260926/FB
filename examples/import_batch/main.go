// Command import_batch starts a local loopback IMAP service with the
// MULTIAPPEND extension, imports the three fixture drafts as one atomic batch
// through app.ImportBatch, reads the committed messages back and writes the
// result as JSON.
//
// Run from the repository root:
//
//	go run ./examples/import_batch out/demo.json
package main

import (
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"path/filepath"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/app"
	"github.com/emersion/go-imap/v2/imapclient"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-imap/v2/imapserver/imapmemserver"
)

// demoOutput is the JSON document described in app/CONTRACT.md.
type demoOutput struct {
	UIDs    []uint32 `json:"uids"`
	UIDNext uint32   `json:"uid_next"`
	Bodies  []string `json:"bodies"`
}

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintf(os.Stderr, "usage: %s <output.json>\n", filepath.Base(os.Args[0]))
		os.Exit(2)
	}
	if err := run(os.Args[1]); err != nil {
		fmt.Fprintf(os.Stderr, "import_batch: %v\n", err)
		os.Exit(1)
	}
}

func run(outputPath string) error {
	messages, err := loadMessages()
	if err != nil {
		return err
	}

	// Build the in-memory backend with an INBOX and opt the server in to the
	// MULTIAPPEND capability.
	user := imapmemserver.NewUser("fixture-user", "fixture-only")
	if err := user.Create("INBOX", nil); err != nil {
		return err
	}
	backend := imapmemserver.New()
	backend.AddUser(user)

	server := imapserver.New(&imapserver.Options{
		Caps: imap.CapSet{
			imap.CapIMAP4rev1:   {},
			imap.CapUIDPlus:     {},
			imap.CapLiteralPlus: {},
			imap.CapMultiAppend: {},
		},
		InsecureAuth: true,
		Logger:       log.New(io.Discard, "", 0),
		NewSession: func(*imapserver.Conn) (imapserver.Session, *imapserver.GreetingData, error) {
			return backend.NewSession(), nil, nil
		},
	})

	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return fmt.Errorf("listen loopback: %w", err)
	}
	serveErr := make(chan error, 1)
	go func() { serveErr <- server.Serve(ln) }()
	defer func() {
		_ = server.Close()
		<-serveErr
	}()

	// Import the whole group atomically through the real application consumer.
	data, err := app.ImportBatch(imapmemserver.NewUserSession(user), "INBOX", messages)
	if err != nil {
		return fmt.Errorf("ImportBatch: %w", err)
	}
	uids, ok := data.UIDs.Nums()
	if !ok {
		return fmt.Errorf("batch returned a non-static UID set %q", data.UIDs.String())
	}
	uidNumbers := make([]uint32, len(uids))
	for i, uid := range uids {
		uidNumbers[i] = uint32(uid)
	}

	// Read the committed messages back over a real IMAP connection.
	committed, uidNext, err := readBack(ln.Addr().String())
	if err != nil {
		return err
	}

	bodies := make([]string, len(committed))
	for i, msg := range committed {
		bodies[i] = string(msg)
	}

	out := demoOutput{
		UIDs:    uidNumbers,
		UIDNext: uidNext,
		Bodies:  bodies,
	}
	if err := writeJSON(outputPath, out); err != nil {
		return err
	}
	fmt.Printf("imported %d messages atomically; uids=%v uid_next=%d -> %s\n",
		len(out.UIDs), out.UIDs, out.UIDNext, outputPath)
	return nil
}

// loadMessages reads the three fixtures and assigns the contract flags and
// internal dates.
func loadMessages() ([]app.Message, error) {
	names := []string{"first", "second", "third"}
	messages := make([]app.Message, 0, len(names))
	for i, name := range names {
		body, err := os.ReadFile(filepath.Join("fixtures", name+".eml"))
		if err != nil {
			return nil, fmt.Errorf("read fixture %s: %w", name, err)
		}
		messages = append(messages, app.Message{
			Body: body,
			Time: time.Date(2024, 2, 3+i, 9, 0, 0, 0, time.UTC),
		})
	}
	messages[0].Flags = []imap.Flag{imap.FlagSeen}
	messages[1].Flags = []imap.Flag{imap.FlagFlagged}
	return messages, nil
}

// readBack logs in, selects INBOX and fetches every message body plus the
// mailbox UIDNEXT.
func readBack(addr string) ([][]byte, uint32, error) {
	conn, err := net.Dial("tcp", addr)
	if err != nil {
		return nil, 0, fmt.Errorf("dial: %w", err)
	}
	client := imapclient.New(conn, nil)
	defer client.Close()

	if err := client.Login("fixture-user", "fixture-only").Wait(); err != nil {
		return nil, 0, err
	}
	if _, err := client.Select("INBOX", nil).Wait(); err != nil {
		return nil, 0, fmt.Errorf("select: %w", err)
	}

	var seqSet imap.SeqSet
	seqSet.AddRange(1, 0) // the dynamic range 1:*
	got, err := client.Fetch(seqSet, &imap.FetchOptions{
		UID:         true,
		BodySection: []*imap.FetchItemBodySection{{Peek: true}},
	}).Collect()
	if err != nil {
		return nil, 0, fmt.Errorf("fetch: %w", err)
	}

	status, err := client.Status("INBOX", &imap.StatusOptions{UIDNext: true}).Wait()
	if err != nil {
		return nil, 0, fmt.Errorf("status: %w", err)
	}

	bodies := make([][]byte, 0, len(got))
	for _, msg := range got {
		bodies = append(bodies, msg.FindBodySection(&imap.FetchItemBodySection{Peek: true}))
	}
	return bodies, uint32(status.UIDNext), nil
}

func writeJSON(path string, out demoOutput) error {
	if dir := filepath.Dir(path); dir != "." && dir != "" {
		if err := os.MkdirAll(dir, 0o755); err != nil {
			return fmt.Errorf("create output directory: %w", err)
		}
	}
	encoded, err := json.MarshalIndent(out, "", "  ")
	if err != nil {
		return err
	}
	encoded = append(encoded, '\n')
	if err := os.WriteFile(path, encoded, 0o644); err != nil {
		return fmt.Errorf("write output: %w", err)
	}
	return nil
}
