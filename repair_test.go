package mscfb

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"errors"
	"io"
	"os"
	"testing"
	"unicode/utf16"
)

// taskCountingReader counts underlying ReadAt requests and bytes, mirroring the
// billing model of the object-storage platform this library feeds.
type taskCountingReader struct {
	r     io.ReaderAt
	calls int
	bytes int64
}

func (c *taskCountingReader) ReadAt(p []byte, off int64) (int, error) {
	c.calls++
	c.bytes += int64(len(p))
	return c.r.ReadAt(p, off)
}

func taskMSCFBError(t *testing.T, err error) Error {
	t.Helper()
	var me Error
	if !errors.As(err, &me) {
		t.Fatalf("expected mscfb.Error, got %T: %v", err, err)
	}
	return me
}

func taskFindFile(t *testing.T, doc *Reader, name string) *File {
	t.Helper()
	for _, f := range doc.File {
		if f.Name == name {
			return f
		}
	}
	t.Fatalf("stream %q not found; entries: %v", name, doc.File)
	return nil
}

func taskFirstDiff(a, b []byte) int {
	n := len(a)
	if len(b) < n {
		n = len(b)
	}
	for i := 0; i < n; i++ {
		if a[i] != b[i] {
			return i
		}
	}
	return n
}

func taskPatternData(n int, seed byte) []byte {
	b := make([]byte, n)
	for i := range b {
		b[i] = seed + byte(i*7+(i>>3))
	}
	return b
}

func taskEncodeName(name string) []byte {
	u := utf16.Encode([]rune(name))
	b := make([]byte, 64) // 32 UTF-16 code units, zero padded
	for i, r := range u {
		if i >= 32 {
			break
		}
		binary.LittleEndian.PutUint16(b[i*2:], r)
	}
	return b
}

func taskNameLength(name string) uint16 {
	return uint16(2 * (len(utf16.Encode([]rune(name))) + 1))
}

func taskFmtSHA(b [32]byte) string {
	const hex = "0123456789abcdef"
	out := make([]byte, 64)
	for i, v := range b {
		out[i*2] = hex[v>>4]
		out[i*2+1] = hex[v&0xf]
	}
	return string(out)
}

// ---------------------------------------------------------------------------
// Minimal CFB builder. Lays out one FAT sector (sector 0), one directory
// sector (sector 1) and one miniFAT sector (sector 2); enough for the small
// fixtures built here. It records every stream's chain so tests can corrupt
// links before serializing.
// ---------------------------------------------------------------------------

type taskStream struct {
	name    string
	data    []byte
	shuffle bool // assign regular chain sectors in shuffled physical order
}

type taskCFB struct {
	ss         int
	shift      uint16
	major      uint16
	fat        []uint32
	miniFat    []uint32
	secData    map[int][]byte
	nextSec    int
	fatSec     int
	dirSec     int
	miniFatSec int
	dirBuf     []byte
	miniSpace  []byte
	miniLocs   []int
	chains     map[string][]uint32
}

func newTaskCFB(t *testing.T, shift uint16, streams []taskStream) *taskCFB {
	t.Helper()
	ss := 1 << shift
	entries := ss / 4
	b := &taskCFB{
		ss:         ss,
		shift:      shift,
		major:      3,
		fat:        make([]uint32, entries),
		miniFat:    make([]uint32, entries),
		secData:    map[int][]byte{},
		fatSec:     0,
		dirSec:     1,
		miniFatSec: 2,
		nextSec:    3,
		chains:     map[string][]uint32{},
	}
	if shift == 12 {
		b.major = 4
	}
	for i := range b.fat {
		b.fat[i] = freeSect
	}
	for i := range b.miniFat {
		b.miniFat[i] = freeSect
	}
	b.fat[b.fatSec] = fatSect
	b.fat[b.dirSec] = endOfChain
	b.fat[b.miniFatSec] = endOfChain

	var miniStreams, regStreams []taskStream
	for _, s := range streams {
		if int64(len(s.data)) < miniStreamCutoffSize {
			miniStreams = append(miniStreams, s)
		} else {
			regStreams = append(regStreams, s)
		}
	}

	// Pack mini streams into the global mini address space (64-byte minisectors).
	miniID := uint32(0)
	for _, s := range miniStreams {
		n := (len(s.data) + 63) / 64
		chain := make([]uint32, n)
		off := len(b.miniSpace)
		b.miniSpace = append(b.miniSpace, make([]byte, n*64)...)
		copy(b.miniSpace[off:], s.data)
		for k := 0; k < n; k++ {
			id := miniID + uint32(k)
			chain[k] = id
			if k+1 < n {
				b.miniFat[id] = id + 1
			} else {
				b.miniFat[id] = endOfChain
			}
		}
		miniID += uint32(n)
		b.chains[s.name] = chain
	}
	// Place the mini space in regular sectors (the ministream chain).
	if len(b.miniSpace) > 0 {
		nSec := (len(b.miniSpace) + ss - 1) / ss
		for k := 0; k < nSec; k++ {
			sec := b.alloc()
			b.miniLocs = append(b.miniLocs, sec)
			start := k * ss
			end := start + ss
			if end > len(b.miniSpace) {
				end = len(b.miniSpace)
			}
			copy(b.secData[sec], b.miniSpace[start:end])
			if k+1 < nSec {
				b.fat[sec] = uint32(b.miniLocs[k+1])
			} else {
				b.fat[sec] = endOfChain
			}
		}
	}

	// Place regular streams.
	for _, s := range regStreams {
		n := (len(s.data) + ss - 1) / ss
		ids := make([]int, n)
		for k := range ids {
			ids[k] = b.alloc()
		}
		order := ids
		if s.shuffle {
			perm := make([]int, n)
			copy(perm, ids)
			seed := uint32(12345 + len(s.name)*7)
			for k := n - 1; k > 0; k-- {
				seed = seed*1103515245 + 12345
				j := int((seed >> 16) % uint32(k+1))
				perm[k], perm[j] = perm[j], perm[k]
			}
			order = perm
		}
		chain := make([]uint32, n)
		for k, sec := range order {
			chain[k] = uint32(sec)
			start := k * ss
			end := start + ss
			if end > len(s.data) {
				end = len(s.data)
			}
			copy(b.secData[sec], s.data[start:end])
			if k+1 < n {
				b.fat[sec] = uint32(order[k+1])
			} else {
				b.fat[sec] = endOfChain
			}
		}
		b.chains[s.name] = chain
	}

	// Directory entries: index 0 = Root; streams follow; Root.child -> first
	// stream and streams are linked through rightSibling.
	if 1+len(streams) > ss/128 {
		t.Fatalf("builder: too many directory entries %d for sector size %d", 1+len(streams), ss)
	}
	b.dirBuf = make([]byte, ss)
	putEntry := func(idx int, name string, typ uint8, left, right, child uint32, start uint32, size int64) {
		e := b.dirBuf[idx*128:]
		copy(e[0:64], taskEncodeName(name))
		binary.LittleEndian.PutUint16(e[64:66], taskNameLength(name))
		e[66] = typ
		e[67] = 1 // black
		binary.LittleEndian.PutUint32(e[68:72], left)
		binary.LittleEndian.PutUint32(e[72:76], right)
		binary.LittleEndian.PutUint32(e[76:80], child)
		binary.LittleEndian.PutUint32(e[116:120], start)
		if b.major == 4 {
			binary.LittleEndian.PutUint64(e[120:128], uint64(size))
		} else {
			binary.LittleEndian.PutUint32(e[120:124], uint32(size))
		}
	}
	rootStart := uint32(endOfChain)
	var rootSize int64
	if len(b.miniLocs) > 0 {
		rootStart = uint32(b.miniLocs[0])
		rootSize = int64(len(b.miniSpace))
	}
	firstChild := uint32(noStream)
	if len(streams) > 0 {
		firstChild = 1
	}
	putEntry(0, "Root Entry", rootStorage, noStream, noStream, firstChild, rootStart, rootSize)
	for i, s := range streams {
		idx := i + 1
		right := uint32(noStream)
		if i+1 < len(streams) {
			right = uint32(idx + 1)
		}
		putEntry(idx, s.name, stream, noStream, right, noStream, b.chains[s.name][0], int64(len(s.data)))
	}
	return b
}

func (b *taskCFB) alloc() int {
	s := b.nextSec
	b.nextSec++
	b.secData[s] = make([]byte, b.ss)
	return s
}

// assemble serializes the header and all sectors into a CFB byte image.
func (b *taskCFB) assemble() []byte {
	ss := b.ss
	fatBuf := make([]byte, ss)
	for i, v := range b.fat {
		binary.LittleEndian.PutUint32(fatBuf[i*4:], v)
	}
	b.secData[b.fatSec] = fatBuf
	mfBuf := make([]byte, ss)
	for i, v := range b.miniFat {
		binary.LittleEndian.PutUint32(mfBuf[i*4:], v)
	}
	b.secData[b.miniFatSec] = mfBuf
	b.secData[b.dirSec] = b.dirBuf

	out := make([]byte, ss*(b.nextSec+1))
	h := out[0:512]
	binary.LittleEndian.PutUint64(h[0:8], signature)
	binary.LittleEndian.PutUint16(h[24:26], 0x003E)
	binary.LittleEndian.PutUint16(h[26:28], b.major)
	binary.LittleEndian.PutUint16(h[30:32], b.shift)
	binary.LittleEndian.PutUint16(h[32:34], 0xFFFE) // little-endian byte order marker
	if b.major > 3 {
		binary.LittleEndian.PutUint32(h[40:44], 1) // number of directory sectors
	}
	binary.LittleEndian.PutUint32(h[44:48], 1) // number of FAT sectors
	binary.LittleEndian.PutUint32(h[48:52], uint32(b.dirSec))
	if len(b.miniLocs) > 0 {
		binary.LittleEndian.PutUint32(h[60:64], uint32(b.miniFatSec))
		binary.LittleEndian.PutUint32(h[64:68], 1) // number of mini FAT sectors
	} else {
		binary.LittleEndian.PutUint32(h[60:64], endOfChain)
		binary.LittleEndian.PutUint32(h[64:68], 0)
	}
	binary.LittleEndian.PutUint32(h[68:72], endOfChain) // no DIFAT sectors
	binary.LittleEndian.PutUint32(h[72:76], 0)
	for i := 0; i < 109; i++ {
		v := freeSect
		if i == 0 {
			v = uint32(b.fatSec)
		}
		binary.LittleEndian.PutUint32(h[76+i*4:80+i*4], v)
	}
	for n, sec := range b.secData {
		if len(sec) != ss {
			panic("builder sector size mismatch")
		}
		copy(out[(n+1)*ss:(n+2)*ss], sec)
	}
	return out
}

func buildTaskCFB(t *testing.T, shift uint16, streams []taskStream) []byte {
	t.Helper()
	return newTaskCFB(t, shift, streams).assemble()
}

// ---------------------------------------------------------------------------
// Compatibility: 4096-byte sectors (v4) and shuffled sector placement must
// read back byte-identical content through sequential and scattered access.
// ---------------------------------------------------------------------------

func TestTaskV4ShuffledCompatibility(t *testing.T) {
	mini := taskPatternData(3000, 0x10)
	big := taskPatternData(120000, 0x40)
	plain := taskPatternData(5000, 0x70)
	img := buildTaskCFB(t, 12, []taskStream{
		{name: "Mini", data: mini},
		{name: "Big", data: big, shuffle: true},
		{name: "Plain", data: plain},
	})
	doc, err := New(bytes.NewReader(img))
	if err != nil {
		t.Fatalf("New v4 shuffled file: %v", err)
	}
	for _, tc := range []struct {
		name string
		want []byte
	}{
		{"Mini", mini}, {"Big", big}, {"Plain", plain},
	} {
		f := taskFindFile(t, doc, tc.name)
		got, err := io.ReadAll(f)
		if err != nil {
			t.Fatalf("%s ReadAll: %v", tc.name, err)
		}
		if !bytes.Equal(got, tc.want) {
			t.Fatalf("%s content mismatch: got %d want %d (first diff %d)", tc.name, len(got), len(tc.want), taskFirstDiff(got, tc.want))
		}
		rec := make([]byte, len(tc.want))
		for off := 0; off < len(tc.want); off += 777 {
			buf := make([]byte, 777)
			n, rerr := f.ReadAt(buf, int64(off))
			if rerr != nil && rerr != io.EOF {
				t.Fatalf("%s ReadAt@%d: %v", tc.name, off, rerr)
			}
			copy(rec[off:], buf[:n])
		}
		if !bytes.Equal(rec, tc.want) {
			t.Fatalf("%s ReadAt reconstruction mismatch (first diff %d)", tc.name, taskFirstDiff(rec, tc.want))
		}
	}
}

// Legal shuffled v3 file too (sector arrangement scrambled, 512-byte sectors).
func TestTaskV3ShuffledCompatibility(t *testing.T) {
	big := taskPatternData(20000, 0x55) // 40 sectors
	img := buildTaskCFB(t, 9, []taskStream{{name: "Scrambled", data: big, shuffle: true}})
	doc, err := New(bytes.NewReader(img))
	if err != nil {
		t.Fatalf("New shuffled v3 file: %v", err)
	}
	f := taskFindFile(t, doc, "Scrambled")
	got, err := io.ReadAll(f)
	if err != nil {
		t.Fatalf("ReadAll: %v", err)
	}
	if !bytes.Equal(got, big) {
		t.Fatalf("shuffled content mismatch (first diff %d)", taskFirstDiff(got, big))
	}
}

// ---------------------------------------------------------------------------
// Bad stream chains: the stream read must return mscfb.Error while every byte
// delivered before the error is genuine content; sibling streams stay readable.
// ---------------------------------------------------------------------------

func TestTaskBadStreamChains(t *testing.T) {
	goodMini := taskPatternData(100, 0x01)
	goodReg := taskPatternData(5000, 0x02)
	badData := taskPatternData(5120, 0x03)

	cases := []struct {
		name      string
		corrupt   func(b *taskCFB, ch []uint32)
		prefixLen int
	}{
		{
			name: "self-loop at tail",
			corrupt: func(b *taskCFB, ch []uint32) {
				b.fat[ch[len(ch)-1]] = ch[len(ch)-1]
			},
			prefixLen: len(badData),
		},
		{
			name: "cycle back into middle",
			corrupt: func(b *taskCFB, ch []uint32) {
				b.fat[ch[7]] = ch[2]
			},
			prefixLen: 8 * 512,
		},
		{
			name: "link to free sector",
			corrupt: func(b *taskCFB, ch []uint32) {
				b.fat[ch[len(ch)-1]] = freeSect
			},
			prefixLen: len(badData),
		},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			b := newTaskCFB(t, 9, []taskStream{
				{name: "GoodMini", data: goodMini},
				{name: "GoodReg", data: goodReg},
				{name: "Bad", data: badData},
			})
			badChain := b.chains["Bad"]
			if len(badChain) != 10 {
				t.Fatalf("expected 10 Bad sectors, got %d", len(badChain))
			}
			tc.corrupt(b, badChain)
			img := b.assemble()

			doc, err := New(bytes.NewReader(img))
			if err != nil {
				t.Fatalf("per-stream corruption must not fail open: %v", err)
			}
			bad := taskFindFile(t, doc, "Bad")

			// Full read: bytes delivered must be exactly the genuine prefix.
			got, rerr := io.ReadAll(bad)
			me := taskMSCFBError(t, rerr)
			if me.Typ() != ErrRead {
				t.Fatalf("expected ErrRead, got typ %d (%v)", me.Typ(), rerr)
			}
			wantPrefix := badData[:tc.prefixLen]
			if len(got) != tc.prefixLen {
				t.Fatalf("delivered %d bytes before error, want %d", len(got), tc.prefixLen)
			}
			if !bytes.Equal(got, wantPrefix) {
				t.Fatalf("delivered bytes are not the stream's genuine content (first diff %d)", taskFirstDiff(got, wantPrefix))
			}

			// Chunked reads accumulate the same prefix and surface the error.
			if _, err := bad.Seek(0, 0); err != nil {
				t.Fatalf("Seek(0): %v", err)
			}
			var acc []byte
			chunkErr := error(nil)
			buf := make([]byte, 512)
			for {
				n, err := bad.Read(buf)
				acc = append(acc, buf[:n]...)
				if err != nil {
					chunkErr = err
					break
				}
			}
			taskMSCFBError(t, chunkErr)
			if !bytes.Equal(acc, wantPrefix) {
				t.Fatalf("chunked accumulation mismatch: got %d want %d", len(acc), tc.prefixLen)
			}

			// A failed read must not poison the cursor: seek back to start and
			// ReadAt must return the true first bytes.
			if _, err := bad.Seek(0, 0); err != nil {
				t.Fatalf("Seek(0) after error: %v", err)
			}
			first := make([]byte, 64)
			n, err := bad.ReadAt(first, 0)
			if err != nil && err != io.EOF {
				t.Fatalf("re-read at 0 after failure: %v", err)
			}
			if !bytes.Equal(first[:n], badData[:n]) {
				t.Fatal("re-reading from start returned foreign data")
			}

			// Sibling streams are intact and byte-identical.
			for _, nm := range []string{"GoodMini", "GoodReg"} {
				f := taskFindFile(t, doc, nm)
				want := goodMini
				if nm == "GoodReg" {
					want = goodReg
				}
				got2, err := io.ReadAll(f)
				if err != nil {
					t.Fatalf("sibling %s must read cleanly: %v", nm, err)
				}
				if !bytes.Equal(got2, want) {
					t.Fatalf("sibling %s content changed", nm)
				}
			}
		})
	}
}

// Structural loops in the directory / mini-management chains must fail at New.
func TestTaskStructuralLoopsOpenError(t *testing.T) {
	streams := []taskStream{{name: "Only", data: taskPatternData(100, 0x09)}}

	t.Run("directory chain loop", func(t *testing.T) {
		b := newTaskCFB(t, 9, streams)
		b.fat[b.dirSec] = uint32(b.dirSec)
		if _, err := New(bytes.NewReader(b.assemble())); err == nil {
			t.Fatal("expected New error for looping directory chain")
		} else {
			taskMSCFBError(t, err)
		}
	})
	t.Run("miniFAT sector chain loop", func(t *testing.T) {
		b := newTaskCFB(t, 9, streams)
		b.fat[b.miniFatSec] = uint32(b.miniFatSec)
		if _, err := New(bytes.NewReader(b.assemble())); err == nil {
			t.Fatal("expected New error for looping miniFAT chain")
		} else {
			taskMSCFBError(t, err)
		}
	})
	t.Run("ministream chain loop", func(t *testing.T) {
		b := newTaskCFB(t, 9, streams)
		if len(b.miniLocs) == 0 {
			t.Fatal("expected a ministream")
		}
		last := b.miniLocs[len(b.miniLocs)-1]
		b.fat[last] = uint32(last)
		if _, err := New(bytes.NewReader(b.assemble())); err == nil {
			t.Fatal("expected New error for looping ministream chain")
		} else {
			taskMSCFBError(t, err)
		}
	})
}

// The committed looped.cfb fixture: Report's self-loop surfaces as mscfb.Error
// with the full genuine content; the other streams are unchanged.
func TestTaskLoopedFixture(t *testing.T) {
	data, err := os.ReadFile("test/looped.cfb")
	if err != nil {
		t.Skipf("fixture missing: %v", err)
	}
	doc, err := New(bytes.NewReader(data))
	if err != nil {
		t.Fatalf("looped.cfb should open (per-stream damage): %v", err)
	}
	wantHash := map[string]string{
		"Report": "1babed5263fad2e60bcdd5d97a4290c7c7489f7fea6fd8667517b6439ced72de",
		"Notes":  "8b638cd4435546cd16a3881e4b710df11419e4b031065060c00584c2c0572c6b",
		"Image":  "3498a48e7aa2e84977a5ec93cde94a5e10ea45b26fb39a93e8fd9870ec85a0a0",
	}
	for name, hash := range wantHash {
		f := taskFindFile(t, doc, name)
		got, rerr := io.ReadAll(f)
		sum := sha256.Sum256(got)
		if taskFmtSHA(sum) != hash {
			t.Fatalf("%s content hash changed: got %s", name, taskFmtSHA(sum))
		}
		if name == "Report" {
			taskMSCFBError(t, rerr)
		} else if rerr != nil {
			t.Fatalf("%s should read cleanly: %v", name, rerr)
		}
	}
}

// ---------------------------------------------------------------------------
// Quantitative budgets. Baselines are request counts of the original
// implementation on the committed fixtures with the same io.Copy(sha256)
// full-parse pattern as cmd/cfbcat.
// ---------------------------------------------------------------------------

func TestTaskFullParseRequestBudget(t *testing.T) {
	baseline := map[string]int{
		"test/test.doc":       2190,
		"test/test.xls":       64,
		"test/test.ppt":       160,
		"test/test.msg":       498,
		"test/novpapplan.doc": 233,
		"test/large.cfb":      5960,
	}
	for path, base := range baseline {
		data, err := os.ReadFile(path)
		if err != nil {
			t.Skipf("fixture %s missing: %v", path, err)
		}
		cc := &taskCountingReader{r: bytes.NewReader(data)}
		doc, err := New(cc)
		if err != nil {
			t.Fatalf("%s open: %v", path, err)
		}
		for _, f := range doc.File {
			if f.Size <= 0 {
				continue
			}
			h := sha256.New()
			if _, err := io.Copy(h, f); err != nil {
				t.Fatalf("%s stream %s read: %v", path, f.Name, err)
			}
		}
		limit := base * 35 / 100
		if cc.calls > limit {
			t.Errorf("%s: %d requests, budget 35%% of %d = %d", path, cc.calls, base, limit)
		}
		t.Logf("%s: %d requests vs baseline %d (%.1f%%, limit %d)", path, cc.calls, base,
			float64(cc.calls)*100/float64(base), limit)
	}
}

func TestTaskRandomHeadTailCostRatio(t *testing.T) {
	data, err := os.ReadFile("test/large.cfb")
	if err != nil {
		t.Skipf("large.cfb missing: %v", err)
	}
	measure := func(off int64) int {
		cc := &taskCountingReader{r: bytes.NewReader(data)}
		doc, err := New(cc)
		if err != nil {
			t.Fatalf("open: %v", err)
		}
		f := taskFindFile(t, doc, "Payload")
		buf := make([]byte, 512)
		if _, err := f.ReadAt(buf, off); err != nil && err != io.EOF {
			t.Fatalf("ReadAt@%d: %v", off, err)
		}
		return cc.calls
	}
	head := measure(0)
	tail := measure(2999296) // (3000000/512 - 1)*512
	t.Logf("head requests=%d tail requests=%d", head, tail)
	if tail > head*3 || head > tail*3 {
		t.Fatalf("tail/head cost ratio out of range: head=%d tail=%d", head, tail)
	}
}

func TestTaskSmallStreamByteBudget(t *testing.T) {
	data, err := os.ReadFile("test/large.cfb")
	if err != nil {
		t.Skipf("large.cfb missing: %v", err)
	}
	cc := &taskCountingReader{r: bytes.NewReader(data)}
	doc, err := New(cc)
	if err != nil {
		t.Fatalf("open: %v", err)
	}
	meta := taskFindFile(t, doc, "Meta")
	if _, err := io.ReadAll(meta); err != nil {
		t.Fatalf("read Meta: %v", err)
	}
	limit := int64(len(data)) * 5 / 100
	t.Logf("Meta-only fetched %d bytes of %d (%.2f%%, limit %d)", cc.bytes, len(data),
		float64(cc.bytes)*100/float64(len(data)), limit)
	if cc.bytes > limit {
		t.Fatalf("small stream fetch %d bytes exceeds 5%% of file (%d)", cc.bytes, limit)
	}
}
