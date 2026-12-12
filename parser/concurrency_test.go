package parser

import (
	"bytes"
	"context"
	"sync"
	"testing"
)

func TestConcurrentGetLogs(t *testing.T) {
	data := readTestJournal(t, "testdata/compressed_after_entry.journal.gz")
	journal, err := OpenFile(bytes.NewReader(data))
	if err != nil {
		t.Fatal(err)
	}
	defer journal.Close()

	var wg sync.WaitGroup
	for i := 0; i < 8; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			n := 0
			for range journal.GetLogs(context.Background()) {
				n++
			}
			if n != 58 {
				t.Errorf("got %d entries, want 58", n)
			}
		}()
	}
	wg.Wait()
}
