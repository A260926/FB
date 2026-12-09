package nutsdb

import (
	"errors"
	"fmt"
	"testing"
)

// TestSelectiveMergeMMapMode exercises the merge gate and kept-file hint path
// under the mmap RW manager, where the active file is memory mapped while the
// merge gate reads it through a separate descriptor.
func TestSelectiveMergeMMapMode(t *testing.T) {
	dir := t.TempDir()
	opt := testMergeOptions(dir, true)
	opt.RWMode = MMap
	db := mustOpen(t, opt)
	if err := db.Update(func(tx *Tx) error { return tx.NewKVBucket("kv") }); err != nil {
		t.Fatal(err)
	}

	const cold, hot = 2000, 200
	model := btreeKV{}
	ver := 0
	put := func(k string) {
		ver++
		v := []byte(fmt.Sprintf("%s#%d#mmap-pad", k, ver))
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
		for op := 0; op < 900; op++ {
			if op%20 == 0 {
				del(fmt.Sprintf("c%05d", (round*41+op)%cold))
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
	db = mustOpen(t, opt)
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
