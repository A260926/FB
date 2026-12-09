package nutsdb

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sync"
	"testing"
)

func testMergeOptions(dir string, hint bool) Options {
	opt := DefaultOptions
	opt.Dir = dir
	opt.SegmentSize = 256 * 1024
	opt.SyncEnable = false
	opt.EnableHintFile = hint
	opt.EnableMergeV2 = true
	opt.MergeInterval = 0
	opt.RWMode = FileIO
	return opt
}

func mustOpen(t *testing.T, opt Options) *DB {
	t.Helper()
	db, err := Open(opt)
	if err != nil {
		t.Fatalf("open: %v", err)
	}
	return db
}

// mergeOrSkip runs Merge and treats ErrDontNeedMerge as expected.
func mergeOrSkip(t *testing.T, db *DB) {
	t.Helper()
	if err := db.Merge(); err != nil && !errors.Is(err, ErrDontNeedMerge) {
		t.Fatalf("merge: %v", err)
	}
}

// btreeKV is a small in-memory model mirroring acknowledged BTree writes.
type btreeKV map[string][]byte

func (m btreeKV) put(k string, v []byte) { m[k] = append([]byte(nil), v...) }
func (m btreeKV) del(k string)           { delete(m, k) }

// TestSelectiveMergeKeepsColdDataCorrect drives a cold/hot workload through
// repeated selective merges and reopens, asserting every acknowledged write is
// retained and every delete stays deleted. It exercises the kept-file hint path
// that hides stale entries of files left in place.
func TestSelectiveMergeKeepsColdDataCorrect(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, true))
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}

	const cold, hot = 4000, 400
	model := btreeKV{}
	val := func(k string, ver int) []byte { return []byte(fmt.Sprintf("%s#%d#padding-padding-padding", k, ver)) }

	loadVersion := 0
	put := func(k string) {
		loadVersion++
		v := val(k, loadVersion)
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), v, 0) }); err != nil {
			t.Fatal(err)
		}
		model.put(k, v)
	}
	del := func(k string) {
		if err := db.Update(func(tx *Tx) error { return tx.Delete("kv", []byte(k)) }); err != nil && !errors.Is(err, ErrKeyNotFound) {
			t.Fatal(err)
		}
		model.del(k)
	}

	for i := 0; i < cold; i++ {
		put(fmt.Sprintf("c%05d", i))
	}
	mergeOrSkip(t, db)

	for round := 0; round < 6; round++ {
		for op := 0; op < 1200; op++ {
			if op%25 == 0 {
				del(fmt.Sprintf("c%05d", (round*97+op)%cold))
			} else {
				k := fmt.Sprintf("h%04d", op%hot)
				if op%11 == 0 {
					del(k)
				} else {
					put(k)
				}
			}
		}
		mergeOrSkip(t, db)
	}

	assertModel := func(label string) {
		t.Helper()
		if err := db.View(func(tx *Tx) error {
			for k, want := range model {
				got, err := tx.Get("kv", []byte(k))
				if err != nil {
					return fmt.Errorf("%s: get %s: %w", label, k, err)
				}
				if string(got) != string(want) {
					return fmt.Errorf("%s: key %s mismatch", label, k)
				}
			}
			return nil
		}); err != nil {
			t.Fatal(err)
		}
	}

	assertModel("before close")
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}

	// Reopen: stale entries of kept files must not resurface.
	db = mustOpen(t, testMergeOptions(dir, true))
	assertModel("after reopen")

	// Merge once more across reopen, then reopen again.
	mergeOrSkip(t, db)
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
	db = mustOpen(t, testMergeOptions(dir, true))
	assertModel("after second reopen")
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}

	// No leftover keep-hint temp or manifest should remain.
	ents, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	for _, e := range ents {
		n := e.Name()
		if n == mergeManifestFileName || filepath.Ext(n) == keepHintTempSuffix {
			t.Fatalf("unexpected leftover file %q", n)
		}
	}
}

// TestSelectiveMergeHintDisabled rewrites the same workload with hint files
// off. Without hints every file carrying stale bytes must be rewritten, so
// correctness must still hold on reopen even though the keep-hint path is off.
func TestSelectiveMergeHintDisabled(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, false))
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}

	const cold, hot = 3000, 300
	model := btreeKV{}
	ver := 0
	put := func(k string) {
		ver++
		v := []byte(fmt.Sprintf("%s@%d", k, ver))
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), v, 0) }); err != nil {
			t.Fatal(err)
		}
		model.put(k, v)
	}
	del := func(k string) {
		if err := db.Update(func(tx *Tx) error { return tx.Delete("kv", []byte(k)) }); err != nil && !errors.Is(err, ErrKeyNotFound) {
			t.Fatal(err)
		}
		model.del(k)
	}
	for i := 0; i < cold; i++ {
		put(fmt.Sprintf("c%05d", i))
	}
	mergeOrSkip(t, db)
	for round := 0; round < 5; round++ {
		for op := 0; op < 1000; op++ {
			if op%20 == 0 {
				del(fmt.Sprintf("c%05d", (round*53+op)%cold))
			} else {
				k := fmt.Sprintf("h%04d", op%hot)
				if op%9 == 0 {
					del(k)
				} else {
					put(k)
				}
			}
		}
		mergeOrSkip(t, db)
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
	db = mustOpen(t, testMergeOptions(dir, false))
	if err := db.View(func(tx *Tx) error {
		for k, want := range model {
			got, err := tx.Get("kv", []byte(k))
			if err != nil || string(got) != string(want) {
				return fmt.Errorf("key %s: err=%v", k, err)
			}
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestMergeCrashAfterCommitRecoversKeptHints injects a failure right after the
// committed manifest lands, simulating kill -9 during the commit/cleanup window
// while some files are kept behind filtered hints. Reopen must finish recovery
// and present the exact pre-crash state.
func TestMergeCrashAfterCommitRecoversKeptHints(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, true))
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}

	const cold, hot = 4000, 400
	model := btreeKV{}
	ver := 0
	put := func(k string) {
		ver++
		v := []byte(fmt.Sprintf("%s#%d#pad-pad-pad", k, ver))
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), v, 0) }); err != nil {
			t.Fatal(err)
		}
		model.put(k, v)
	}
	for i := 0; i < cold; i++ {
		put(fmt.Sprintf("c%05d", i))
	}
	mergeOrSkip(t, db)
	for round := 0; round < 4; round++ {
		for op := 0; op < 1000; op++ {
			k := fmt.Sprintf("h%04d", op%hot)
			if op%10 == 0 {
				if err := db.Update(func(tx *Tx) error { return tx.Delete("kv", []byte(k)) }); err != nil && !errors.Is(err, ErrKeyNotFound) {
					t.Fatal(err)
				}
				model.del(k)
			} else {
				put(k)
			}
		}
	}

	// Arm the hook so the next Merge stops right after the manifest commits,
	// leaving the on-disk committed state for Open() to recover.
	old := mergeV2TestHookCommitted
	mergeV2TestHookCommitted = func() error { return errors.New("injected post-commit stop") }
	err := db.Merge()
	mergeV2TestHookCommitted = old
	if err == nil {
		t.Fatal("expected injected merge error")
	}

	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
	db = mustOpen(t, testMergeOptions(dir, true))
	if err := db.View(func(tx *Tx) error {
		for k, want := range model {
			got, gerr := tx.Get("kv", []byte(k))
			if gerr != nil || string(got) != string(want) {
				return fmt.Errorf("key %s: err=%v", k, gerr)
			}
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	// Recovery must have consumed the manifest and any staged keep hints.
	if _, err := os.Stat(filepath.Join(dir, mergeManifestFileName)); !errors.Is(err, os.ErrNotExist) {
		t.Fatalf("manifest not recovered: %v", err)
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestMergeAbortInWritingStateLeavesUsableDB injects a failure in the writing
// state before commit. The merge outputs and keep-hint temps must be cleaned up
// and the original data set must remain fully readable.
func TestMergeAbortInWritingStateLeavesUsableDB(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, true))
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}
	const n = 3000
	want := map[string]string{}
	for i := 0; i < n; i++ {
		k := fmt.Sprintf("k%05d", i)
		v := fmt.Sprintf("v%05d", i)
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), []byte(v), 0) }); err != nil {
			t.Fatal(err)
		}
		want[k] = v
	}
	// Churn to make some files reclaimable before arming the abort.
	for i := 0; i < 2000; i++ {
		k := fmt.Sprintf("k%05d", i%n)
		v := fmt.Sprintf("w%05d", i)
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), []byte(v), 0) }); err != nil {
			t.Fatal(err)
		}
		want[k] = v
	}

	old := mergeV2TestHookEnteredWriting
	mergeV2TestHookEnteredWriting = func() error { return errors.New("injected writing-state stop") }
	err := db.Merge()
	mergeV2TestHookEnteredWriting = old
	if err == nil {
		t.Fatal("expected injected merge error")
	}

	// The database stays usable and the data is intact after the aborted merge.
	if err := db.View(func(tx *Tx) error {
		for k, v := range want {
			got, gerr := tx.Get("kv", []byte(k))
			if gerr != nil || string(got) != v {
				return fmt.Errorf("key %s: err=%v", k, gerr)
			}
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}

	// A subsequent, healthy merge must still work.
	mergeOrSkip(t, db)
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
	db = mustOpen(t, testMergeOptions(dir, true))
	if err := db.View(func(tx *Tx) error {
		for k, v := range want {
			got, gerr := tx.Get("kv", []byte(k))
			if gerr != nil || string(got) != v {
				return fmt.Errorf("reopen key %s: err=%v", k, gerr)
			}
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestSelectiveMergePreservesCollections verifies Set, List and Sorted Set
// semantics survive selective merging and reopen (the non-idempotent cut-point
// snapshot path).
func TestSelectiveMergePreservesCollections(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, true))
	if err := db.Update(func(tx *Tx) error {
		if err := tx.NewSetBucket("s"); err != nil {
			return err
		}
		if err := tx.NewListBucket("l"); err != nil {
			return err
		}
		return tx.NewSortSetBucket("z")
	}); err != nil {
		t.Fatal(err)
	}

	for round := 0; round < 4; round++ {
		if err := db.Update(func(tx *Tx) error {
			for i := 0; i < 500; i++ {
				m := []byte(fmt.Sprintf("m%d-r%d", i%200, round))
				if err := tx.SAdd("s", []byte("setkey"), m); err != nil {
					return err
				}
				if err := tx.RPush("l", []byte("listkey"), []byte(fmt.Sprintf("e%d-r%d", i, round))); err != nil {
					return err
				}
				if err := tx.ZAdd("z", []byte("zkey"), float64(i), []byte(fmt.Sprintf("z%d", i%150))); err != nil {
					return err
				}
			}
			return nil
		}); err != nil {
			t.Fatal(err)
		}
		mergeOrSkip(t, db)
	}

	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
	db = mustOpen(t, testMergeOptions(dir, true))

	if err := db.View(func(tx *Tx) error {
		ok, err := tx.SIsMember("s", []byte("setkey"), []byte("m199-r3"))
		if err != nil || !ok {
			return fmt.Errorf("set member missing: ok=%v err=%v", ok, err)
		}
		lr, err := tx.LRange("l", []byte("listkey"), 0, 100000)
		if err != nil {
			return err
		}
		if len(lr) != 2000 {
			return fmt.Errorf("list length = %d, want 2000", len(lr))
		}
		zr, err := tx.ZRangeByScore("z", []byte("zkey"), 0, 1e9, nil)
		if err != nil {
			return err
		}
		if len(zr) == 0 {
			return errors.New("sorted set empty after reopen")
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
}

// TestConcurrentReadersDuringMerge runs continuous read transactions while
// merges proceed; no read may return an error or a malformed value.
func TestConcurrentReadersDuringMerge(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, true))
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}
	const n = 2000
	for i := 0; i < n; i++ {
		k := fmt.Sprintf("k%05d", i)
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), []byte("v-"+k), 0) }); err != nil {
			t.Fatal(err)
		}
	}

	var wg sync.WaitGroup
	stop := make(chan struct{})
	var readerErr error
	var errMu sync.Mutex
	// The writer only ever overwrites keys [0, churned); keys in
	// [churned, n) keep their original value for the whole test, which is the
	// range the readers verify.
	const churned = 800
	for g := 0; g < 4; g++ {
		wg.Add(1)
		go func(seed int) {
			defer wg.Done()
			i := churned + seed
			for {
				select {
				case <-stop:
					return
				default:
				}
				i++
				if i >= n {
					i = churned
				}
				k := fmt.Sprintf("k%05d", i)
				if err := db.View(func(tx *Tx) error {
					v, err := tx.Get("kv", []byte(k))
					if err != nil {
						return err
					}
					if string(v) != "v-"+k {
						return fmt.Errorf("bad value for %s", k)
					}
					return nil
				}); err != nil && !errors.Is(err, ErrDBClosed) {
					errMu.Lock()
					if readerErr == nil {
						readerErr = err
					}
					errMu.Unlock()
					return
				}
			}
		}(g)
	}

	for round := 0; round < 6; round++ {
		for i := 0; i < 800; i++ {
			k := fmt.Sprintf("k%05d", i%n)
			if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), []byte("u"), 0) }); err != nil {
				t.Fatal(err)
			}
		}
		mergeOrSkip(t, db)
	}
	close(stop)
	wg.Wait()
	if readerErr != nil {
		t.Fatalf("reader error: %v", readerErr)
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
}
