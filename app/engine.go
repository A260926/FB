// Package app implements the observable stenography candidate search,
// the session/confirmation HTTP API and the native-JS debug page.
//
// The search is an exhaustive segmentation over the raw a-z key string.
// Every complete path is scored with entry costs plus the bigram costs
// between consecutive output words (the first transition starts from the
// current context, initially "<s>"). Outputs are deduplicated by their
// full Unicode string: only the cheapest path of each output survives,
// with a deterministic ID-sequence tie break. Candidates are then sorted
// by (total cost, Unicode scalar order of the output) and truncated to k.
package app

import (
	"encoding/json"
	"errors"
	"fmt"
	"slices"
	"sort"
	"strings"
	"unicode/utf8"
)

const (
	// maxKeysLen is the contract limit on the raw key string.
	maxKeysLen = 16
	// maxK is the contract limit on the precise top-K.
	maxK = 20
	// maxDictEntries is the contract dictionary size limit.
	maxDictEntries = 64
	// maxCodeLen is the contract limit on one entry code length.
	maxCodeLen = 8
	// maxCost is the contract ceiling for entry and bigram costs.
	maxCost = 1000
	// maxSearchStates is the per-search state budget. A search that needs
	// more than this many visited states is rejected with too_complex
	// instead of returning a truncated approximation.
	maxSearchStates = 300000
	// StartContext is the initial bigram context.
	StartContext = "<s>"
)

// ErrTooComplex signals that the per-search state budget was exhausted.
var ErrTooComplex = errors.New("too_complex")

// Entry is one dictionary item.
type Entry struct {
	ID   string `json:"id"`
	Code string `json:"code"`
	Text string `json:"text"`
	Cost int    `json:"cost"`
}

// Bigram is one scored transition between two output words.
type Bigram struct {
	Previous string `json:"previous"`
	Next     string `json:"next"`
	Cost     int    `json:"cost"`
}

// Scenario is the public synthetic input document accepted by NewHandler.
type Scenario struct {
	Provenance    string   `json:"provenance"`
	Keys          string   `json:"keys"`
	K             int      `json:"k"`
	Dictionary    []Entry  `json:"dictionary"`
	Bigrams       []Bigram `json:"bigrams"`
	DefaultBigram int      `json:"defaultBigram"`
}

// Segment is one chosen dictionary entry inside a representative path.
// Start/End are byte (and, for a-z keys, rune) offsets into the decoded
// raw key string.
type Segment struct {
	ID    string `json:"id"`
	Code  string `json:"code"`
	Text  string `json:"text"`
	Start int    `json:"start"`
	End   int    `json:"end"`
}

// Candidate is one deduplicated output with its winning path.
type Candidate struct {
	Text     string    `json:"text"`
	Cost     int       `json:"cost"`
	Segments []Segment `json:"segments"`
}

// ParseScenario decodes and validates the contract scenario document.
// Any contract violation is returned as an error so the HTTP layer can
// explain it with HTTP 400 instead of silently running a broken table.
func ParseScenario(raw []byte) (*Scenario, error) {
	var scn Scenario
	if err := json.Unmarshal(raw, &scn); err != nil {
		return nil, fmt.Errorf("场景 JSON 无法解析: %w", err)
	}
	if len(scn.Dictionary) > maxDictEntries {
		return nil, fmt.Errorf("词条数 %d 超过上限 %d", len(scn.Dictionary), maxDictEntries)
	}
	seenID := make(map[string]bool, len(scn.Dictionary))
	for i, e := range scn.Dictionary {
		if e.ID == "" {
			return nil, fmt.Errorf("dictionary[%d].id 为空", i)
		}
		if seenID[e.ID] {
			return nil, fmt.Errorf("词条 id 不唯一: %q", e.ID)
		}
		seenID[e.ID] = true
		if !validCode(e.Code) {
			return nil, fmt.Errorf("词条 %q 的 code=%q 非法：必须是 1..8 个 a-z 字母", e.ID, e.Code)
		}
		if e.Text == "" || !utf8.ValidString(e.Text) {
			return nil, fmt.Errorf("词条 %q 的 text 必须是非空 Unicode 字符串", e.ID)
		}
		if e.Cost < 0 || e.Cost > maxCost {
			return nil, fmt.Errorf("词条 %q 的 cost=%d 超出 0..%d", e.ID, e.Cost, maxCost)
		}
	}
	seenPair := make(map[string]bool, len(scn.Bigrams))
	for i, b := range scn.Bigrams {
		if b.Previous == "" || b.Next == "" {
			return nil, fmt.Errorf("bigrams[%d] 的 previous/next 不能为空", i)
		}
		if b.Cost < 0 || b.Cost > maxCost {
			return nil, fmt.Errorf("bigrams[%d] (%q -> %q) 的 cost=%d 超出 0..%d", i, b.Previous, b.Next, b.Cost, maxCost)
		}
		key := b.Previous + "\x00" + b.Next
		if seenPair[key] {
			return nil, fmt.Errorf("bigram 对重复定义: %q -> %q", b.Previous, b.Next)
		}
		seenPair[key] = true
	}
	if scn.DefaultBigram < 0 || scn.DefaultBigram > maxCost {
		return nil, fmt.Errorf("defaultBigram=%d 超出 0..%d", scn.DefaultBigram, maxCost)
	}
	if !ValidKeys(scn.Keys) {
		return nil, fmt.Errorf("场景初始 keys=%q 非法：必须是 0..%d 个 a-z 字母", scn.Keys, maxKeysLen)
	}
	if scn.K < 1 || scn.K > maxK {
		return nil, fmt.Errorf("场景 k=%d 超出 1..%d", scn.K, maxK)
	}
	return &scn, nil
}

// ValidKeys reports whether s is a legal raw key string.
func ValidKeys(s string) bool {
	if len(s) > maxKeysLen {
		return false
	}
	for i := 0; i < len(s); i++ {
		if s[i] < 'a' || s[i] > 'z' {
			return false
		}
	}
	return true
}

func validCode(s string) bool {
	if len(s) < 1 || len(s) > maxCodeLen {
		return false
	}
	for i := 0; i < len(s); i++ {
		if s[i] < 'a' || s[i] > 'z' {
			return false
		}
	}
	return true
}

// decoder is the compiled, read-only search table.
type decoder struct {
	entries   []Entry
	bigram    map[string]map[string]int
	defaultBG int
}

func newDecoder(scn *Scenario) *decoder {
	d := &decoder{
		entries:   scn.Dictionary,
		bigram:    make(map[string]map[string]int),
		defaultBG: scn.DefaultBigram,
	}
	for _, b := range scn.Bigrams {
		next := d.bigram[b.Previous]
		if next == nil {
			next = make(map[string]int)
			d.bigram[b.Previous] = next
		}
		next[b.Next] = b.Cost
	}
	return d
}

func (d *decoder) bigramCost(previous, next string) int {
	if m, ok := d.bigram[previous]; ok {
		if c, ok := m[next]; ok {
			return c
		}
	}
	return d.defaultBG
}

// bestPath is the winning representative for one full output string.
type bestPath struct {
	candidate Candidate
	ids       []string
}

// Decode enumerates every complete segmentation of keys under context,
// deduplicates by output, applies the tie breaks and returns the precise
// top-k. It returns ErrTooComplex when the state budget is exceeded.
func (d *decoder) Decode(keys string, k int, context string) ([]Candidate, error) {
	if k < 1 || k > maxK {
		return nil, fmt.Errorf("k=%d 超出 1..%d", k, maxK)
	}
	if context == "" {
		context = StartContext
	}
	// The contract special case: empty keys yield exactly the empty
	// output with cost 0 and an empty (non-null) segment list.
	if keys == "" {
		return []Candidate{{Text: "", Cost: 0, Segments: []Segment{}}}, nil
	}

	// matches[pos] lists dictionary indices whose code matches keys
	// starting at pos. Codes are plain a-z strings and keys are ASCII,
	// so byte slicing is identical to rune slicing.
	matches := make([][]int, len(keys))
	for pos := 0; pos < len(keys); pos++ {
		for ei := range d.entries {
			code := d.entries[ei].Code
			if len(code) <= len(keys)-pos && keys[pos:pos+len(code)] == code {
				matches[pos] = append(matches[pos], ei)
			}
		}
	}

	best := make(map[string]*bestPath)
	states := 0
	tooComplex := false

	var dfs func(pos, cost int, lastWord, text string, ids []string, segs []Segment)
	dfs = func(pos, cost int, lastWord, text string, ids []string, segs []Segment) {
		if tooComplex {
			return
		}
		states++
		if states > maxSearchStates {
			tooComplex = true
			return
		}
		if pos == len(keys) {
			won := Candidate{
				Text:     text,
				Cost:     cost,
				Segments: append([]Segment(nil), segs...),
			}
			cur, exists := best[text]
			if !exists || cost < cur.candidate.Cost ||
				(cost == cur.candidate.Cost && compareIDSequences(ids, cur.ids) < 0) {
				best[text] = &bestPath{
					candidate: won,
					ids:       append([]string(nil), ids...),
				}
			}
			return
		}
		for _, ei := range matches[pos] {
			e := d.entries[ei]
			segmentCost := e.Cost + d.bigramCost(lastWord, e.Text)
			seg := Segment{
				ID:    e.ID,
				Code:  e.Code,
				Text:  e.Text,
				Start: pos,
				End:   pos + len(e.Code),
			}
			nextIDs := make([]string, len(ids)+1)
			copy(nextIDs, ids)
			nextIDs[len(ids)] = e.ID
			nextSegs := make([]Segment, len(segs)+1)
			copy(nextSegs, segs)
			nextSegs[len(segs)] = seg
			dfs(pos+len(e.Code), cost+segmentCost, e.Text, text+e.Text, nextIDs, nextSegs)
			if tooComplex {
				return
			}
		}
	}
	dfs(0, 0, context, "", nil, nil)
	if tooComplex {
		return nil, ErrTooComplex
	}

	candidates := make([]Candidate, 0, len(best))
	for _, bp := range best {
		candidates = append(candidates, bp.candidate)
	}
	sort.Slice(candidates, func(i, j int) bool {
		if candidates[i].Cost != candidates[j].Cost {
			return candidates[i].Cost < candidates[j].Cost
		}
		// Go string comparison is byte-wise; for valid Unicode (JSON
		// strings) UTF-8 byte order equals Unicode scalar order.
		return strings.Compare(candidates[i].Text, candidates[j].Text) < 0
	})
	if len(candidates) > k {
		candidates = candidates[:k]
	}
	return candidates, nil
}

// compareIDSequences orders ID arrays element by element; when one array
// is a prefix of the other the shorter array ranks first. This is exactly
// the contract's representative-path tie break.
func compareIDSequences(a, b []string) int {
	return slices.Compare(a, b)
}
