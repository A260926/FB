package engine

import (
	"encoding/json"
	"os"
	"path/filepath"
	"sort"
	"strings"
)

// Store 把每块轮转板按 JSON 文件保存在本地数据目录，不连接任何外部系统。
type Store struct {
	dir string
}

func NewStore(dir string) (*Store, error) {
	if err := os.MkdirAll(dir, 0o755); err != nil {
		return nil, err
	}
	return &Store{dir: dir}, nil
}

func (s *Store) path(id string) string {
	clean := filepath.Base(id) // 防止路径穿越
	return filepath.Join(s.dir, clean+".json")
}

// Save 原子写入一块板的完整状态（含每回合快照，供回放）。
func (s *Store) Save(m *Match) error {
	if strings.ContainsAny(m.ID, `/\`) {
		return os.ErrInvalid
	}
	data, err := json.MarshalIndent(m, "", "  ")
	if err != nil {
		return err
	}
	tmp := s.path(m.ID) + ".tmp"
	if err := os.WriteFile(tmp, data, 0o644); err != nil {
		return err
	}
	return os.Rename(tmp, s.path(m.ID))
}

// Load 读取一块板。
func (s *Store) Load(id string) (*Match, error) {
	data, err := os.ReadFile(s.path(id))
	if err != nil {
		return nil, err
	}
	var m Match
	if err := json.Unmarshal(data, &m); err != nil {
		return nil, err
	}
	if m.Placement == nil {
		m.Placement = map[string]string{}
	}
	return &m, nil
}

// List 列出已保存板的 ID。
func (s *Store) List() ([]string, error) {
	entries, err := os.ReadDir(s.dir)
	if err != nil {
		return nil, err
	}
	var ids []string
	for _, e := range entries {
		if e.IsDir() || !strings.HasSuffix(e.Name(), ".json") {
			continue
		}
		ids = append(ids, strings.TrimSuffix(e.Name(), ".json"))
	}
	sort.Strings(ids)
	return ids, nil
}

// Delete 删除一块板。
func (s *Store) Delete(id string) error {
	err := os.Remove(s.path(id))
	if os.IsNotExist(err) {
		return nil
	}
	return err
}
