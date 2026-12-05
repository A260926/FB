package exam

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"time"
)

// Store persists sessions as individual JSON files.
type Store struct {
	Dir string
}

// NewStore ensures the session directory exists.
func NewStore(dir string) (*Store, error) {
	if dir == "" {
		dir = filepath.Join("data", "sessions")
	}
	if err := os.MkdirAll(dir, 0o755); err != nil {
		return nil, fmt.Errorf("创建会话目录 %s: %w", dir, err)
	}
	return &Store{Dir: dir}, nil
}

func (st *Store) path(id string) string {
	return filepath.Join(st.Dir, id+".json")
}

// Save atomically writes the session so a crash never leaves a half file.
func (st *Store) Save(s *Session) error {
	if s == nil || s.ID == "" {
		return errors.New("无法保存空会话")
	}
	s.UpdatedAt = time.Now().UTC()
	data, err := json.MarshalIndent(s, "", "  ")
	if err != nil {
		return fmt.Errorf("序列化会话: %w", err)
	}
	p := st.path(s.ID)
	tmp := p + ".tmp"
	if err := os.WriteFile(tmp, data, 0o644); err != nil {
		return fmt.Errorf("写入会话临时文件: %w", err)
	}
	if err := os.Rename(tmp, p); err != nil {
		return fmt.Errorf("提交会话文件: %w", err)
	}
	return nil
}

// Load reads a saved session.
func (st *Store) Load(id string) (*Session, error) {
	data, err := os.ReadFile(st.path(id))
	if err != nil {
		return nil, fmt.Errorf("读取会话 %s: %w", id, err)
	}
	var s Session
	if err := json.Unmarshal(data, &s); err != nil {
		return nil, fmt.Errorf("解析会话 %s: %w", id, err)
	}
	if s.ID == "" {
		return nil, fmt.Errorf("会话文件 %s 缺少 id", id)
	}
	return &s, nil
}

// SessionMeta is the list view of a saved session.
type SessionMeta struct {
	ID               string    `json:"id"`
	Candidate        string    `json:"candidate"`
	CurrentCardID    string    `json:"currentCardId"`
	CurrentCardTitle string    `json:"currentCardTitle"`
	BudgetSec        int       `json:"budgetSec"`
	UsedSec          int       `json:"usedSec"`
	Rounds           int       `json:"rounds"`
	ActiveEvidence   int       `json:"activeEvidence"`
	UpdatedAt        time.Time `json:"updatedAt"`
	CreatedAt        time.Time `json:"createdAt"`
}

// List returns saved sessions, newest first.
func (st *Store) List() ([]SessionMeta, error) {
	entries, err := os.ReadDir(st.Dir)
	if err != nil {
		return nil, fmt.Errorf("读取会话目录: %w", err)
	}
	metas := []SessionMeta{}
	for _, ent := range entries {
		if ent.IsDir() || filepath.Ext(ent.Name()) != ".json" {
			continue
		}
		id := ent.Name()[:len(ent.Name())-len(".json")]
		s, err := st.Load(id)
		if err != nil {
			continue // skip unreadable files rather than failing the whole list
		}
		meta := SessionMeta{
			ID:        s.ID,
			Candidate: s.Candidate,
			BudgetSec: s.BudgetSec,
			Rounds:    len(s.Rounds),
			UpdatedAt: s.UpdatedAt,
			CreatedAt: s.CreatedAt,
			UsedSec:   s.UsedSec(-1),
		}
		for _, e := range s.Evidence {
			if e.Active {
				meta.ActiveEvidence++
			}
		}
		if c, ok := s.CurrentCard(); ok {
			meta.CurrentCardID = c.ID
			meta.CurrentCardTitle = c.Title
		} else if r := s.CurrentRound(); r != nil {
			meta.CurrentCardID = r.CardID
		}
		metas = append(metas, meta)
	}
	sort.Slice(metas, func(i, j int) bool { return metas[i].UpdatedAt.After(metas[j].UpdatedAt) })
	return metas, nil
}

// GraphStore persists the edited graph as an override file; the embedded
// twelve-card demo stays as the built-in default.
type GraphStore struct {
	OverridePath string
	DefaultBytes []byte
}

// Load returns the edited graph when present, otherwise the built-in demo.
func (gs *GraphStore) Load() (*Graph, error) {
	if gs.OverridePath != "" {
		if data, err := os.ReadFile(gs.OverridePath); err == nil {
			return ParseGraph(data)
		} else if !errors.Is(err, os.ErrNotExist) {
			return nil, fmt.Errorf("读取编辑后的图: %w", err)
		}
	}
	return ParseGraph(gs.DefaultBytes)
}

// Save validates and persists an edited graph.
func (gs *GraphStore) Save(g *Graph) error {
	if err := g.Validate(); err != nil {
		return err
	}
	if gs.OverridePath == "" {
		return errors.New("未配置图保存路径")
	}
	if err := os.MkdirAll(filepath.Dir(gs.OverridePath), 0o755); err != nil {
		return fmt.Errorf("创建图目录: %w", err)
	}
	data, err := json.MarshalIndent(g, "", "  ")
	if err != nil {
		return fmt.Errorf("序列化图: %w", err)
	}
	tmp := gs.OverridePath + ".tmp"
	if err := os.WriteFile(tmp, data, 0o644); err != nil {
		return fmt.Errorf("写入图临时文件: %w", err)
	}
	return os.Rename(tmp, gs.OverridePath)
}

// Reset removes the override so the built-in demo graph is used again.
func (gs *GraphStore) Reset() error {
	if gs.OverridePath == "" {
		return nil
	}
	err := os.Remove(gs.OverridePath)
	if err != nil && !errors.Is(err, os.ErrNotExist) {
		return fmt.Errorf("恢复默认图失败: %w", err)
	}
	return nil
}

// ParseGraph decodes and validates graph JSON.
func ParseGraph(data []byte) (*Graph, error) {
	var g Graph
	if err := json.Unmarshal(data, &g); err != nil {
		return nil, fmt.Errorf("图 JSON 解析失败: %w", err)
	}
	if err := g.Validate(); err != nil {
		return nil, err
	}
	return &g, nil
}
