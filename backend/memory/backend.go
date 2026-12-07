// A memory backend.
package memory

import (
	"errors"
	"sync"
	"time"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/backend"
)

// Backend is an in-memory IMAP backend implementing backend.BackendUpdater.
//
// All mutable state is guarded by mu. Mutation methods build event snapshots
// under the lock and only emit them (which waits for the server to broadcast)
// after releasing it, so network writes never happen while holding the state
// lock.
type Backend struct {
	users map[string]*User

	// updates carries backend updates to the server dispatcher.
	updates chan backend.Update

	mu sync.RWMutex
}

func (be *Backend) Login(_ *imap.ConnInfo, username, password string) (backend.User, error) {
	be.mu.RLock()
	user, ok := be.users[username]
	be.mu.RUnlock()
	if ok && user.password == password {
		return user, nil
	}

	return nil, errors.New("Bad username or password")
}

// Updates implements backend.BackendUpdater.
func (be *Backend) Updates() <-chan backend.Update {
	return be.updates
}

// emit hands an update to the server and waits until the server has broadcast
// it (the update's Done channel is closed by the dispatcher). This gives
// command handlers a deterministic event-before-tagged-OK ordering for the
// connection that triggered the mutation.
func (be *Backend) emit(update backend.Update) {
	if be == nil || be.updates == nil {
		return
	}
	be.updates <- update
	<-update.Done()
}

// New creates a memory backend with a single "username"/"password" user and a
// seeded INBOX containing one \Seen message with UID 6.
func New() *Backend {
	body := "From: contact@example.org\r\n" +
		"To: contact@example.org\r\n" +
		"Subject: A little message, just for you\r\n" +
		"Date: Wed, 11 May 2016 14:31:59 +0000\r\n" +
		"Message-ID: <0000000@localhost/>\r\n" +
		"Content-Type: text/plain\r\n" +
		"\r\n" +
		"Hi there :)"

	be := &Backend{
		users:   make(map[string]*User),
		updates: make(chan backend.Update, 256),
	}

	user := &User{
		username:  "username",
		password:  "password",
		be:        be,
		mailboxes: make(map[string]*Mailbox),
	}

	user.mailboxes["INBOX"] = &Mailbox{
		name:    "INBOX",
		user:    user,
		nextUID: 7, // The seeded message has UID 6, so UIDNEXT is 7.
		Messages: []*Message{
			{
				Uid:   6,
				Date:  time.Now(),
				Flags: []string{imap.SeenFlag},
				Size:  uint32(len(body)),
				Body:  []byte(body),
			},
		},
	}

	be.users[user.username] = user
	return be
}
