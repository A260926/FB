package outbox

import (
	"context"
	"errors"
	"net"
	"strings"
	"sync"
	"time"

	smtp "github.com/emersion/go-smtp"
)

type Job struct {
	ID        string   `json:"id"`
	From      string   `json:"from"`
	To        []string `json:"to"`
	Message   string   `json:"message"`
	State     string   `json:"state"`
	Revision  uint64   `json:"revision"`
	Attempts  int      `json:"attempts"`
	LastError string   `json:"last_error,omitempty"`
}

type Service struct {
	mu    sync.Mutex
	store Store
	relay string
}

func New(store Store, relay string) (*Service, error) {
	if _, err := store.List(); err != nil {
		return nil, err
	}
	return &Service{store: store, relay: relay}, nil
}
func (s *Service) Create(j Job) (Job, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if !validID.MatchString(j.ID) || j.From == "" || len(j.To) == 0 || !strings.Contains(j.Message, "\r\n\r\n") {
		return Job{}, errors.New("invalid message")
	}
	addresses := append([]string{j.From}, j.To...)
	seen := map[string]bool{}
	for i, a := range addresses {
		if strings.ContainsAny(a, "\r\n<>") || !strings.Contains(a, "@") {
			return Job{}, errors.New("invalid envelope")
		}
		if i > 0 {
			if seen[a] {
				return Job{}, errors.New("duplicate recipient")
			}
			seen[a] = true
		}
	}
	if _, err := s.store.Load(j.ID); err == nil {
		return Job{}, errors.New("duplicate job")
	} else if !errors.Is(err, ErrNotFound) {
		return Job{}, err
	}
	j.To = append([]string(nil), j.To...)
	j.State = "queued"
	j.Revision = 1
	j.Attempts = 0
	j.LastError = ""
	return j, s.store.Save(j)
}
func (s *Service) Get(id string) (Job, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.store.Load(id)
}

// Attempt currently records only one outcome for the whole immutable message.
func (s *Service) Attempt(ctx context.Context, id string) (Job, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	j, err := s.store.Load(id)
	if err != nil {
		return Job{}, err
	}
	if j.State == "sent" {
		return j, nil
	}
	conn, err := (&net.Dialer{Timeout: 3 * time.Second}).DialContext(ctx, "tcp", s.relay)
	if err == nil {
		c := smtp.NewClient(conn)
		c.CommandTimeout = 3 * time.Second
		c.SubmissionTimeout = 3 * time.Second
		err = c.SendMail(j.From, j.To, strings.NewReader(j.Message))
		c.Close()
	}
	j.Attempts++
	j.Revision++
	if err != nil {
		j.State = "failed"
		j.LastError = err.Error()
	} else {
		j.State = "sent"
		j.LastError = ""
	}
	if e := s.store.Save(j); e != nil {
		return j, e
	}
	return j, err
}
