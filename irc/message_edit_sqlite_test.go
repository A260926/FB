//go:build sqlite

// Copyright (c) 2026 Ergo Chat contributors
// released under the MIT license

package irc

import (
	"context"
	"database/sql"
	"encoding/json"
	"testing"

	_ "modernc.org/sqlite"
)

// meSQLiteStripEditFields rewrites the history blob for msgid into the legacy
// JSON shape written by builds before ergo.chat/message-edit: the Revision and
// EditedAt fields are removed so the server must read the record as revision 0.
func meSQLiteStripEditFields(t *testing.T, dbPath, msgid string) {
	t.Helper()
	db, err := sql.Open("sqlite", dbPath)
	if err != nil {
		t.Fatalf("open sqlite for legacy rewrite: %v", err)
	}
	defer db.Close()

	var id int64
	var blob []byte
	if err := db.QueryRow(`SELECT id, data FROM history WHERE msgid = ? LIMIT 1;`, msgid).Scan(&id, &blob); err != nil {
		t.Fatalf("load history row %s for legacy rewrite: %v", msgid, err)
	}

	var raw map[string]json.RawMessage
	if err := json.Unmarshal(blob, &raw); err != nil {
		t.Fatalf("unmarshal history blob: %v", err)
	}
	delete(raw, "Revision")
	delete(raw, "EditedAt")
	legacy, err := json.Marshal(raw)
	if err != nil {
		t.Fatalf("marshal legacy blob: %v", err)
	}
	if _, err := db.Exec(`UPDATE history SET data = ? WHERE id = ?;`, legacy, id); err != nil {
		t.Fatalf("rewrite legacy blob: %v", err)
	}
}

// meSQLiteAcquireWriteLock opens the history database from the test process and
// holds an immediate write transaction until the returned release function is
// called. This forces the server's next edit transaction to fail with
// SQLITE_BUSY (the server config uses a short busy timeout), exercising the
// STORAGE_ERROR path without replacing any production handler.
func meSQLiteAcquireWriteLock(t *testing.T, dbPath string) (release func()) {
	t.Helper()
	db, err := sql.Open("sqlite", dbPath+"?_pragma=busy_timeout(5000)")
	if err != nil {
		t.Fatalf("open sqlite lock db: %v", err)
	}
	ctx := context.Background()
	conn, err := db.Conn(ctx)
	if err != nil {
		t.Fatalf("sqlite conn for lock: %v", err)
	}
	if _, err := conn.ExecContext(ctx, `BEGIN IMMEDIATE;`); err != nil {
		_ = conn.Close()
		_ = db.Close()
		t.Fatalf("acquire sqlite write lock: %v", err)
	}
	return func() {
		_, _ = conn.ExecContext(context.Background(), `ROLLBACK;`)
		_ = conn.Close()
		_ = db.Close()
	}
}
