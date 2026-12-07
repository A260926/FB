package main

import (
	"encoding/json"
	"fmt"
)

// A HistoryEntry is one complete user operation. It stores the serialized
// project before and after the operation. Both payloads are validated before
// use, so replay is atomic and undo/redo restore proposal status, conflict
// data and every comment anchor exactly.
type HistoryEntry struct {
	Kind    string          `json:"kind"`
	Forward json.RawMessage `json:"forward"`
	Inverse json.RawMessage `json:"inverse"`
}

// History is a pure command stack. View switching does not touch it.
type History struct {
	entries []HistoryEntry
	redo    []HistoryEntry
	limit   int
}

func NewHistory(limit int) *History {
	if limit <= 0 {
		limit = 200
	}
	return &History{limit: limit, entries: []HistoryEntry{}, redo: []HistoryEntry{}}
}

func snapshot(p *Project) json.RawMessage {
	raw, err := marshalProject(p)
	if err != nil {
		panic(err)
	}
	return raw
}

func (h *History) Record(kind string, before, after *Project) {
	h.entries = append(h.entries, HistoryEntry{
		Kind: kind, Forward: snapshot(after), Inverse: snapshot(before),
	})
	if len(h.entries) > h.limit {
		h.entries = h.entries[len(h.entries)-h.limit:]
	}
	h.redo = nil
}

func restore(raw json.RawMessage, current **Project) error {
	p, err := ParseProject(raw)
	if err != nil {
		return fmt.Errorf("restore failed: %w", err)
	}
	*current = p
	return nil
}

func (h *History) Undo(current **Project) (bool, error) {
	if len(h.entries) == 0 {
		return false, nil
	}
	entry := h.entries[len(h.entries)-1]
	if err := restore(entry.Inverse, current); err != nil {
		return false, err
	}
	h.entries = h.entries[:len(h.entries)-1]
	h.redo = append(h.redo, entry)
	return true, nil
}

func (h *History) Redo(current **Project) (bool, error) {
	if len(h.redo) == 0 {
		return false, nil
	}
	entry := h.redo[len(h.redo)-1]
	if err := restore(entry.Forward, current); err != nil {
		return false, err
	}
	h.redo = h.redo[:len(h.redo)-1]
	h.entries = append(h.entries, entry)
	return true, nil
}

func (h *History) CanUndo() bool  { return len(h.entries) > 0 }
func (h *History) CanRedo() bool  { return len(h.redo) > 0 }
func (h *History) UndoCount() int { return len(h.entries) }
func (h *History) RedoCount() int { return len(h.redo) }

// Validate checks every replayed state before an imported history is
// installed, so a corrupt history cannot half-load.
func (h *History) Validate() error {
	for i, e := range h.entries {
		if _, err := ParseProject(e.Inverse); err != nil {
			return fmt.Errorf("invalid history entry at history.entries[%d].inverse: %s", i, err.Error())
		}
		if _, err := ParseProject(e.Forward); err != nil {
			return fmt.Errorf("invalid history entry at history.entries[%d].forward: %s", i, err.Error())
		}
	}
	for i, e := range h.redo {
		if _, err := ParseProject(e.Inverse); err != nil {
			return fmt.Errorf("invalid history entry at history.redo[%d].inverse: %s", i, err.Error())
		}
		if _, err := ParseProject(e.Forward); err != nil {
			return fmt.Errorf("invalid history entry at history.redo[%d].forward: %s", i, err.Error())
		}
	}
	return nil
}

type historyFile struct {
	Entries []HistoryEntry `json:"entries"`
	Redo    []HistoryEntry `json:"redo"`
}

func (h *History) MarshalJSON() ([]byte, error) {
	return json.Marshal(historyFile{
		Entries: append([]HistoryEntry{}, h.entries...),
		Redo:    append([]HistoryEntry{}, h.redo...),
	})
}

func (h *History) UnmarshalJSON(data []byte) error {
	var f historyFile
	if err := json.Unmarshal(data, &f); err != nil {
		return err
	}
	for i, e := range f.Entries {
		if _, err := ParseProject(e.Inverse); err != nil {
			return fmt.Errorf("invalid history entry at history.entries[%d].inverse: %s", i, err.Error())
		}
		if _, err := ParseProject(e.Forward); err != nil {
			return fmt.Errorf("invalid history entry at history.entries[%d].forward: %s", i, err.Error())
		}
	}
	for i, e := range f.Redo {
		if _, err := ParseProject(e.Inverse); err != nil {
			return fmt.Errorf("invalid history entry at history.redo[%d].inverse: %s", i, err.Error())
		}
		if _, err := ParseProject(e.Forward); err != nil {
			return fmt.Errorf("invalid history entry at history.redo[%d].forward: %s", i, err.Error())
		}
	}
	h.entries = f.Entries
	if h.entries == nil {
		h.entries = []HistoryEntry{}
	}
	h.redo = f.Redo
	if h.redo == nil {
		h.redo = []HistoryEntry{}
	}
	if h.limit <= 0 {
		h.limit = 200
	}
	return nil
}
