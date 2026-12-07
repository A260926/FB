//go:build !sqlite

// Copyright (c) 2026 Ergo Chat contributors
// released under the MIT license

package irc

import "testing"

// Stub implementations for builds without the sqlite tag. The message-edit
// acceptance suite is run with `-tags sqlite` (see task_support/run.sh); these
// stubs only keep the test package compilable in other build configurations.

func meSQLiteStripEditFields(t *testing.T, dbPath, msgid string) {
	t.Skip("message-edit SQLite tests require the sqlite build tag")
}

func meSQLiteAcquireWriteLock(t *testing.T, dbPath string) (release func()) {
	t.Skip("message-edit SQLite tests require the sqlite build tag")
	return nil
}
