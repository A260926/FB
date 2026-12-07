package outbox

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"regexp"
)

var validID = regexp.MustCompile(`^[A-Za-z0-9_-]{1,64}$`)

type Store interface {
	List() ([]Job, error)
	Load(string) (Job, error)
	Save(Job) error
}

type FileStore struct{ Dir string }

func OpenStore(dir string) (*FileStore, error) {
	if err := os.MkdirAll(dir, 0700); err != nil {
		return nil, err
	}
	return &FileStore{Dir: dir}, nil
}
func (s *FileStore) Load(id string) (Job, error) {
	var j Job
	if !validID.MatchString(id) {
		return j, ErrNotFound
	}
	data, err := os.ReadFile(filepath.Join(s.Dir, id+".json"))
	if errors.Is(err, os.ErrNotExist) {
		return j, ErrNotFound
	}
	if err != nil {
		return j, err
	}
	err = json.Unmarshal(data, &j)
	if err != nil {
		return j, err
	}
	normalize(&j)
	return j, nil
}
func (s *FileStore) List() ([]Job, error) {
	entries, err := os.ReadDir(s.Dir)
	if err != nil {
		return nil, err
	}
	jobs := []Job{}
	for _, ent := range entries {
		if filepath.Ext(ent.Name()) != ".json" {
			continue
		}
		id := ent.Name()[:len(ent.Name())-5]
		j, err := s.Load(id)
		if err != nil {
			return nil, err
		}
		jobs = append(jobs, j)
	}
	return jobs, nil
}

// normalize backfills recipient state for snapshots written by the earlier
// whole-message version, which only stored the envelope list.
func normalize(j *Job) {
	if len(j.Recipients) > 0 {
		return
	}
	initial := StatePending
	switch j.State {
	case jobSent:
		initial = StateDelivered
	case "failed":
		initial = StateRetryable
	}
	j.Recipients = make([]Recipient, len(j.To))
	for i, a := range j.To {
		j.Recipients[i] = Recipient{Address: a, State: initial}
	}
}

// Save replaces one complete snapshot. An error may leave either old or new
// snapshot on disk after a system crash; never a partially decoded JSON file.
func (s *FileStore) Save(j Job) error {
	if !validID.MatchString(j.ID) {
		return errors.New("invalid job id")
	}
	data, err := json.Marshal(j)
	if err != nil {
		return err
	}
	f, err := os.CreateTemp(s.Dir, ".snapshot-")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	if _, err = f.Write(data); err != nil {
		f.Close()
		return err
	}
	if err = f.Sync(); err != nil {
		f.Close()
		return err
	}
	if err = f.Close(); err != nil {
		return err
	}
	if err = os.Rename(f.Name(), filepath.Join(s.Dir, j.ID+".json")); err != nil {
		return err
	}
	d, err := os.Open(s.Dir)
	if err != nil {
		return err
	}
	defer d.Close()
	return d.Sync()
}
