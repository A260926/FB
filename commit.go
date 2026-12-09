package wal

import (
	"encoding/json"
	"hash/fnv"
	"io/ioutil"
	"os"
	"path/filepath"
)

// commitFileName is the best-effort recovery anchor stored inside a binary
// log directory. Its name is shorter than 20 bytes and does not match the
// 20-digit segment naming convention, so the segment loader ignores it.
const commitFileName = "commit"

// commitManifest records the durable state of a binary log at the last
// commit point (an explicit Sync, Close, segment cycle or truncate). It is
// only used to recover a tail damaged by an unclean shutdown; structural
// frame scanning remains the source of truth and works for logs written by
// older versions that have no manifest.
type commitManifest struct {
	Version  int              `json:"version"`
	Segments map[string]int64 `json:"segments"` // segment base name -> committed file size
	Tail     string           `json:"tail"`     // base name of the tail segment
	Frames   []commitFrame    `json:"frames"`   // committed tail frames, in order
}

// commitFrame describes one committed tail frame. End is the exclusive byte
// offset of the frame within its segment file and Hash is the FNV-1a 64 hash
// of the frame's encoded bytes.
type commitFrame struct {
	End  int64  `json:"end"`
	Hash uint64 `json:"hash"`
}

func (l *Log) commitPath() string {
	return filepath.Join(l.path, commitFileName)
}

// writeCommit persists the current commit anchor. It is best effort: any
// failure is ignored because recovery can always fall back to structural
// scanning of the segment frames.
func (l *Log) writeCommit() {
	if l.opts.LogFormat != Binary {
		return
	}
	m := &commitManifest{
		Version:  1,
		Segments: map[string]int64{},
	}
	for _, s := range l.segments {
		fi, err := os.Stat(s.path)
		if err != nil {
			continue
		}
		m.Segments[filepath.Base(s.path)] = fi.Size()
	}
	if len(l.segments) > 0 {
		tail := l.segments[len(l.segments)-1]
		m.Tail = filepath.Base(tail.path)
		// The active tail's in-memory buffer mirrors its file contents and
		// epos describes every frame. Record boundaries plus hashes so that
		// recovery can verify the committed prefix after external damage.
		if len(tail.epos) > 0 &&
			len(tail.ebuf) >= tail.epos[len(tail.epos)-1].end {
			h := fnv.New64a()
			for _, p := range tail.epos {
				h.Reset()
				_, _ = h.Write(tail.ebuf[p.pos:p.end])
				m.Frames = append(m.Frames, commitFrame{
					End:  int64(p.end),
					Hash: h.Sum64(),
				})
			}
		}
	}
	data, err := json.Marshal(m)
	if err != nil {
		return
	}
	_ = l.atomicWrite(l.commitPath(), data)
}

func (l *Log) readCommit() *commitManifest {
	data, err := ioutil.ReadFile(l.commitPath())
	if err != nil {
		return nil
	}
	var m commitManifest
	if err := json.Unmarshal(data, &m); err != nil || m.Version != 1 {
		return nil
	}
	if m.Segments == nil || m.Tail == "" {
		return nil
	}
	return &m
}

// recoveryBoundary combines the structural frame scan of the tail segment
// with the commit anchor and returns the byte length and frame positions that
// should be kept after recovery.
//
// The structural scan (epos/validLen/clean) already removes a frame that is
// truncated or has an impossible size header. The anchor additionally lets
// recovery detect damage that framing alone cannot see:
//
//   - A cut followed by zero padding can make the torn frame look complete,
//     with its payload mixed from original bytes and zeroes. Frame hashes
//     identify the first unverified frame and recovery stops at its start.
//   - A run of zero bytes appended after a committed end is indistinguishable
//     from zero-length entries by framing alone; when the anchor proves the
//     committed end and the trailing bytes are all zeroes, they are padding.
//
// Anything the anchor cannot verify is left to the structural scan, so no
// syntactically complete frame is ever dropped.
func (l *Log) recoveryBoundary(s *segment, data []byte, epos []bpos,
	validLen int, clean bool) (int, []bpos) {
	cut := validLen
	keep := epos

	m := l.readCommit()
	if m == nil || m.Tail != filepath.Base(s.path) {
		// No usable anchor (legacy directory or stale manifest): apply the
		// structural scan plus the zero-tail arbitration policy.
		return anchorlessBoundary(data, epos, validLen, clean)
	}
	committedSize, hasSize := m.Segments[m.Tail]

	if len(m.Frames) > 0 {
		// Verify the committed frames against the current bytes at their
		// original, contiguous offsets.
		verified := 0
		verifiedEnd := 0
		allVerified := true
		start := 0
		h := fnv.New64a()
		for _, f := range m.Frames {
			end := int(f.End)
			if end <= start || end > len(data) {
				allVerified = false
				break
			}
			h.Reset()
			_, _ = h.Write(data[start:end])
			if h.Sum64() != f.Hash {
				allVerified = false
				break
			}
			verified++
			verifiedEnd = end
			start = end
		}

		if !allVerified {
			// The first unverified committed frame is the damage point. Keep
			// exactly the structurally scanned frames ending at that boundary;
			// the scanned frames and committed frames are aligned for the
			// verified prefix.
			cut = verifiedEnd
			keep = epos[:frameCountAt(epos, cut)]
			return cut, keep
		}

		committedEnd := int(m.Frames[len(m.Frames)-1].End)
		if len(data) == committedEnd {
			// The tail is exactly at its committed boundary.
			return len(data), epos
		}
		if len(data) > committedEnd && allZeroBytes(data[committedEnd:]) {
			// Zero padding past the last commit point. The anchor is
			// authoritative for the committed prefix; trim the zero tail.
			cut = committedEnd
			keep = epos[:frameCountAt(epos, cut)]
			return cut, keep
		}
		// The extra bytes contain non-zero frames that were written after the
		// last anchor commit (the anchor may predate a crash). Keep the full
		// structural prefix rather than dropping complete entries.
		return cut, keep
	}

	// The anchor carries no tail frame table. This happens when the tail
	// segment was created by a segment cycle but never received an entry (a
	// cycle can land immediately after the final write), so its committed
	// size is zero. A zero-filled file here is pure tail damage.
	if hasSize && committedSize == 0 && len(data) > 0 && allZeroBytes(data) {
		return 0, nil
	}
	// Otherwise the recorded size still marks a committed boundary; trim a
	// zero-only suffix past it when the frame table is unavailable.
	if hasSize && committedSize > 0 {
		ce := int(committedSize)
		if ce < len(data) && allZeroBytes(data[ce:]) {
			return ce, epos[:frameCountAt(epos, ce)]
		}
	}
	return anchorlessBoundary(data, epos, validLen, clean)
}

// anchorlessBoundary is the recovery policy for a binary tail with no usable
// commit anchor (notably a directory written by an older wal version).
//
// The structural scan has already removed a frame truncated in its size
// header or payload. When the whole file nevertheless scans as complete
// frames and ends with a run of zero bytes, that run is ambiguous: a zero
// byte is the encoding of a zero-length entry, but a power cut can also leave
// zero padding or complete a torn frame with zeroes. Framing cannot tell the
// two apart, so recovery keeps only the frames that end before the start of
// the trailing zero run and truncates everything after it. This guarantees
// that no phantom entry and no zero-mixed torn entry is retained; entries in
// the removed tail were not verifiable and may be lost.
func anchorlessBoundary(data []byte, epos []bpos, validLen int,
	clean bool) (int, []bpos) {
	if !clean {
		return validLen, epos
	}
	// Start of the maximal trailing run of zero bytes.
	z := len(data)
	for z > 0 && data[z-1] == 0 {
		z--
	}
	if z == len(data) {
		// The last byte is non-zero; no zero-padding tail to arbitrate.
		return validLen, epos
	}
	// Keep every frame whose exclusive end is at or before z. A frame that
	// spans z touches the zero run and is treated as damaged.
	n := frameCountAt(epos, z)
	cut := 0
	if n > 0 {
		cut = epos[n-1].end
	}
	return cut, epos[:n]
}

func allZeroBytes(b []byte) bool {
	for _, c := range b {
		if c != 0 {
			return false
		}
	}
	return true
}
