package nutsdb

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"testing"
)

// TestOpenRecoversInterruptedMergeFromDisk simulates SIGKILL during the
// writing phase of a merge. A writing-state manifest is on disk together with:
//   - merge files from a prior completed merge that the interrupted merge had
//     decided to keep (KeepFileIDs),
//   - a bogus merge output from the interrupted run that is NOT kept and must be
//     purged,
//   - a stray keep-hint temp that must be removed.
//
// The original positive data files are untouched. A fresh Open must recover
// automatically and expose the full data set.
func TestOpenRecoversInterruptedMergeFromDisk(t *testing.T) {
	dir := t.TempDir()
	db := mustOpen(t, testMergeOptions(dir, true))
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}
	const n = 2000
	want := map[string]string{}
	put := func(k, v string) {
		if err := db.Update(func(tx *Tx) error { return tx.Put("kv", []byte(k), []byte(v), 0) }); err != nil {
			t.Fatal(err)
		}
		want[k] = v
	}
	for i := 0; i < n; i++ {
		put(fmt.Sprintf("k%05d", i), fmt.Sprintf("v%05d", i))
	}
	// Churn and merge until the frequency gate actually runs a merge and real
	// merge output files exist on disk.
	var mergeIDs []int64
	for attempt := 0; attempt < 20; attempt++ {
		for i := 0; i < 2000; i++ {
			put(fmt.Sprintf("k%05d", (attempt*2000+i)%n), fmt.Sprintf("u%d", attempt))
		}
		mergeOrSkip(t, db)
		var enumErr error
		_, mergeIDs, enumErr = enumerateDataFileIDs(dir)
		if enumErr != nil {
			t.Fatal(enumErr)
		}
		if len(mergeIDs) > 0 {
			break
		}
	}
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}

	userIDs, _, err := enumerateDataFileIDs(dir)
	if err != nil {
		t.Fatal(err)
	}
	if len(mergeIDs) == 0 {
		t.Fatal("test setup expected real merge files from a completed merge")
	}

	// Forge the interrupted writing state: prior merge files are kept, and a
	// new bogus merge output (the interrupted run's partial file) is not.
	bogusSeq := 0
	for _, fid := range mergeIDs {
		if seq := GetMergeSeq(fid); seq >= bogusSeq {
			bogusSeq = seq + 1
		}
	}
	bogusFid := GetMergeFileID(bogusSeq)
	bogusPath := getDataPath(bogusFid, dir)
	if err := os.WriteFile(bogusPath, []byte("partial-merge-output"), 0o644); err != nil {
		t.Fatal(err)
	}
	strayTemp := filepath.Join(dir, "stray"+keepHintTempSuffix)
	if err := os.WriteFile(strayTemp, []byte{1, 2, 3}, 0o644); err != nil {
		t.Fatal(err)
	}

	manifest := &mergeManifest{
		Status:            manifestStatusWriting,
		MergeSeqMax:       -1,
		PendingOldFileIDs: append([]int64(nil), userIDs...),
		KeepFileIDs:       append([]int64(nil), mergeIDs...),
	}
	if _, err := writeMergeManifest(dir, manifest); err != nil {
		t.Fatal(err)
	}

	// A fresh Open must recover: purge the bogus output, drop the temp and
	// manifest, preserve the kept merge files and the positive data files.
	db = mustOpen(t, testMergeOptions(dir, true))
	if _, err := os.Stat(bogusPath); !errors.Is(err, os.ErrNotExist) {
		t.Fatalf("bogus interrupted merge output not purged: %v", err)
	}
	if _, err := os.Stat(strayTemp); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("stray keep-hint temp not removed")
	}
	if _, err := os.Stat(filepath.Join(dir, mergeManifestFileName)); !errors.Is(err, os.ErrNotExist) {
		t.Fatalf("manifest left behind: %v", err)
	}
	for _, fid := range mergeIDs {
		if _, err := os.Stat(getDataPath(fid, dir)); err != nil {
			t.Fatalf("kept merge file %d was wrongly removed: %v", fid, err)
		}
	}
	if err := db.View(func(tx *Tx) error {
		for k, v := range want {
			got, err := tx.Get("kv", []byte(k))
			if err != nil || string(got) != v {
				return fmt.Errorf("key %s: err=%v", k, err)
			}
		}
		return nil
	}); err != nil {
		t.Fatal(err)
	}

	// The recovered database stays fully operational, including further merges
	// and another reopen.
	mergeOrSkip(t, db)
	if err := db.Close(); err != nil {
		t.Fatal(err)
	}
	db = mustOpen(t, testMergeOptions(dir, true))
	if err := db.View(func(tx *Tx) error {
		for k, v := range want {
			got, err := tx.Get("kv", []byte(k))
			if err != nil || string(got) != v {
				return fmt.Errorf("reopen key %s: err=%v", k, err)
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
