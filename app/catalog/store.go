package catalog

import (
	"encoding/json"
	"fmt"
	"os"
	"sync"
)

type Card struct {
	ID      string `json:"id"`
	OwnerID string `json:"ownerId"`
}
type Owner struct {
	ID   string `json:"id"`
	Name string `json:"name"`
}
type Store struct {
	Cards  []Card           `json:"cards"`
	Owners map[string]Owner `json:"owners"`
	mu     sync.Mutex
	calls  [][]string
}

func Load(path string) (*Store, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	s := &Store{}
	if err = json.Unmarshal(b, s); err != nil {
		return nil, err
	}
	if len(s.Cards) == 0 || len(s.Owners) == 0 {
		return nil, fmt.Errorf("empty catalog")
	}
	return s, nil
}

// OwnersByID is the backend's existing bulk operation. Its call log is diagnostic.
func (s *Store) OwnersByID(ids []string) (map[string]Owner, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.calls = append(s.calls, append([]string(nil), ids...))
	out := make(map[string]Owner, len(ids))
	for _, id := range ids {
		o, ok := s.Owners[id]
		if !ok {
			return nil, fmt.Errorf("owner %q missing", id)
		}
		out[id] = o
	}
	return out, nil
}
func (s *Store) Calls() [][]string {
	s.mu.Lock()
	defer s.mu.Unlock()
	out := make([][]string, len(s.calls))
	for i, v := range s.calls {
		out[i] = append([]string(nil), v...)
	}
	return out
}
