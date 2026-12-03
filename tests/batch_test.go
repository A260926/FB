// SPDX-License-Identifier: BSD-3-Clause

// Copyright (C) 2026 SUSE LLC. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

// Package tests contains black-box tests for the batch inspection entry
// point added to github.com/cyphar/filepath-securejoin. All filesystem
// fixtures are ordinary directories and regular files (plus optional
// symlinks/hard links inside t.TempDir); interface doubles cover quota
// accounting, root closing and cancellation.
package tests

import (
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"syscall"
	"testing"
	"time"

	securejoin "github.com/cyphar/filepath-securejoin"
)

// errScriptedQuota is the failure returned by the scripted meter double.
var errScriptedQuota = errors.New("scripted meter quota failure")

const testChunkSize = 32 << 10 // must match securejoin.readChunkSize

// generousLimits leaves every dimension effectively unlimited for
// behavior-focused tests.
func generousLimits() securejoin.BatchLimits {
	return securejoin.BatchLimits{
		MaxItems:      64,
		MaxFileBytes:  1 << 20,
		MaxBatchBytes: 16 << 20,
	}
}

// writeRule creates rel (relative to dir) with content, creating parent
// directories as needed. It uses ordinary 0644 regular files.
func writeRule(t *testing.T, dir, rel, content string) {
	t.Helper()
	path := filepath.Join(dir, filepath.FromSlash(rel))
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatalf("MkdirAll for %s: %v", rel, err)
	}
	if err := os.WriteFile(path, []byte(content), 0o644); err != nil {
		t.Fatalf("WriteFile %s: %v", rel, err)
	}
}

func sha256Hex(content string) string {
	sum := sha256.Sum256([]byte(content))
	return hex.EncodeToString(sum[:])
}

func entryByID(t *testing.T, res *securejoin.BatchResult, id string) securejoin.BatchEntry {
	t.Helper()
	for _, e := range res.Entries {
		if e.ID == id {
			return e
		}
	}
	t.Fatalf("no audit entry with ID %q (have %d entries)", id, len(res.Entries))
	return securejoin.BatchEntry{}
}

func planWith(items ...securejoin.BatchItem) securejoin.BatchPlan {
	return securejoin.BatchPlan{Items: items}
}

func item(id, name string) securejoin.BatchItem {
	return securejoin.BatchItem{ID: id, Name: name}
}

// TestScanBatch_OK exercises the happy path with nested rule files and
// verifies the audit evidence (identity echo, canonical relative name,
// content, size and digest) and billing totals.
func TestScanBatch_OK(t *testing.T) {
	dir := t.TempDir()
	files := map[string]string{
		"rules/001.txt": "rule-one: deny exec\n",
		"rules/002.txt": "rule-two: allow read\n",
		"top.txt":       "top-level rule\n",
	}
	for rel, content := range files {
		writeRule(t, dir, rel, content)
	}

	plan := planWith(
		item("id-1", "rules/001.txt"),
		item("id-2", "rules/002.txt"),
		item("id-3", "top.txt"),
	)

	res, err := securejoin.ScanBatch(context.Background(), dir, plan,
		securejoin.WithLimits(generousLimits()))
	if err != nil {
		t.Fatalf("ScanBatch returned error: %v", err)
	}
	if !res.Completed {
		t.Fatalf("expected batch completed, result error: %v", res.Err)
	}
	if len(res.Entries) != 3 {
		t.Fatalf("expected 3 entries, got %d", len(res.Entries))
	}

	var totalBytes int64
	for id, rel := range map[string]string{
		"id-1": "rules/001.txt",
		"id-2": "rules/002.txt",
		"id-3": "top.txt",
	} {
		e := entryByID(t, res, id)
		content := files[rel]
		if e.Status != securejoin.EntryOK || e.Code != securejoin.CodeOK {
			t.Errorf("%s: expected OK, got status=%q code=%q err=%v", id, e.Status, e.Code, e.Err)
		}
		if e.Name != rel {
			t.Errorf("%s: caller Name echoed as %q, want %q", id, e.Name, rel)
		}
		if e.Path != rel || e.Canonical != rel {
			t.Errorf("%s: Path=%q Canonical=%q, want both %q", id, e.Path, e.Canonical, rel)
		}
		if string(e.Content) != content {
			t.Errorf("%s: content = %q, want %q", id, e.Content, content)
		}
		if e.SHA256 != sha256Hex(content) {
			t.Errorf("%s: sha256 = %s, want %s", id, e.SHA256, sha256Hex(content))
		}
		if e.Size != int64(len(content)) || e.BytesRead != int64(len(content)) {
			t.Errorf("%s: size=%d bytesRead=%d, want %d", id, e.Size, e.BytesRead, len(content))
		}
		if e.Err != nil {
			t.Errorf("%s: unexpected error record %v", id, e.Err)
		}
		totalBytes += e.BytesRead
	}
	if res.BytesRead != totalBytes {
		t.Errorf("Result.BytesRead=%d, want sum %d", res.BytesRead, totalBytes)
	}

	// The scan is read-only: fixtures must be untouched.
	for rel, content := range files {
		got, err := os.ReadFile(filepath.Join(dir, filepath.FromSlash(rel)))
		if err != nil {
			t.Fatalf("reread %s: %v", rel, err)
		}
		if string(got) != content {
			t.Errorf("fixture %s changed after scan", rel)
		}
	}

	// The result must serialize as audit JSON without error.
	data, err := json.Marshal(res)
	if err != nil {
		t.Fatalf("json.Marshal(result): %v", err)
	}
	var roundTrip securejoin.BatchResult
	if err := json.Unmarshal(data, &roundTrip); err != nil {
		t.Fatalf("json.Unmarshal(result): %v", err)
	}
	if len(roundTrip.Entries) != 3 {
		t.Fatalf("round trip lost entries: %d", len(roundTrip.Entries))
	}
}

// TestScanBatch_DefaultLimits makes sure the no-options entry point is
// directly usable with conservative defaults.
func TestScanBatch_DefaultLimits(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "rule.txt", "default-limits-body")

	res, err := securejoin.ScanBatch(context.Background(), dir, planWith(item("d1", "rule.txt")))
	if err != nil {
		t.Fatalf("ScanBatch with defaults: %v", err)
	}
	if len(res.Entries) != 1 || res.Entries[0].Code != securejoin.CodeOK {
		t.Fatalf("unexpected result: %+v", res.Entries)
	}
	if string(res.Entries[0].Content) != "default-limits-body" {
		t.Fatalf("content not returned: %q", res.Entries[0].Content)
	}
}

// TestScanBatch_DuplicateContentAndAliasesStaySeparate is the core audit
// identity requirement: identical content (and even the same canonical
// path via a symlink alias) must never collapse two plan items into one
// record. Canonical is a path key, not a content hash.
func TestScanBatch_DuplicateContentAndAliasesStaySeparate(t *testing.T) {
	dir := t.TempDir()
	body := "identical rule body\n"
	writeRule(t, dir, "a.txt", body)
	writeRule(t, dir, "b.txt", body) // separate name, identical content
	if err := os.Link(filepath.Join(dir, "a.txt"), filepath.Join(dir, "hard.txt")); err != nil {
		t.Skipf("hard links unsupported in this environment: %v", err)
	}
	if err := os.Symlink("a.txt", filepath.Join(dir, "alias.txt")); err != nil {
		t.Skipf("symlinks unsupported in this environment: %v", err)
	}

	plan := planWith(
		item("id-a", "a.txt"),
		item("id-b", "b.txt"),
		item("id-hard", "hard.txt"),
		item("id-alias", "alias.txt"),
	)
	res, err := securejoin.ScanBatch(context.Background(), dir, plan,
		securejoin.WithLimits(generousLimits()))
	if err != nil {
		t.Fatalf("ScanBatch: %v", err)
	}
	if len(res.Entries) != 4 {
		t.Fatalf("two names with same content were merged: got %d entries, want 4", len(res.Entries))
	}

	digest := sha256Hex(body)
	ids := map[string]bool{}
	for _, e := range res.Entries {
		ids[e.ID] = true
		if e.Code != securejoin.CodeOK {
			t.Errorf("entry %s (%s) not OK: code=%s err=%v", e.ID, e.Name, e.Code, e.Err)
		}
		if e.SHA256 != digest {
			t.Errorf("entry %s digest=%s want %s", e.ID, e.SHA256, digest)
		}
	}
	for _, id := range []string{"id-a", "id-b", "id-hard", "id-alias"} {
		if !ids[id] {
			t.Errorf("caller ID %s missing from audit records", id)
		}
	}

	a := entryByID(t, res, "id-a")
	b := entryByID(t, res, "id-b")
	h := entryByID(t, res, "id-hard")
	alias := entryByID(t, res, "id-alias")

	if a.Canonical != "a.txt" {
		t.Errorf("canonical a = %q", a.Canonical)
	}
	if b.Canonical != "b.txt" {
		t.Errorf("canonical b = %q (content identity must not be used)", b.Canonical)
	}
	if h.Canonical != "hard.txt" {
		t.Errorf("hard-link canonical = %q; hard links are distinct names", h.Canonical)
	}
	if alias.Canonical != "a.txt" {
		t.Errorf("symlink alias canonical = %q, want resolved %q", alias.Canonical, "a.txt")
	}

	groups := res.CanonicalGroups()
	if got := groups["a.txt"]; len(got) != 2 {
		t.Errorf("canonical group a.txt has %d indices %v, want [0 3]-style pair", len(got), got)
	} else {
		groupIDs := map[string]bool{}
		for _, idx := range got {
			groupIDs[res.Entries[idx].ID] = true
		}
		if !groupIDs["id-a"] || !groupIDs["id-alias"] {
			t.Errorf("canonical group for a.txt = %v, want id-a and id-alias", groupIDs)
		}
	}
}

// TestScanBatch_ItemErrors verifies per-entry error categories while the
// batch continues and successful siblings still return evidence.
func TestScanBatch_ItemErrors(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "ok.txt", "present\n")
	if err := os.Mkdir(filepath.Join(dir, "adir"), 0o755); err != nil {
		t.Fatal(err)
	}
	writeRule(t, dir, "afile", "i am a file\n")
	noPermPath := filepath.Join(dir, "noperm.txt")
	writeRule(t, dir, "noperm.txt", "secret\n")
	if err := os.Chmod(noPermPath, 0o000); err != nil {
		t.Fatalf("chmod noperm: %v", err)
	}
	t.Cleanup(func() { _ = os.Chmod(noPermPath, 0o644) })

	plan := planWith(
		item("ok", "ok.txt"),
		item("missing", "missing.txt"),
		item("dir", "adir"),
		item("notdir", "afile/child.txt"),
		item("noperm", "noperm.txt"),
	)
	res, err := securejoin.ScanBatch(context.Background(), dir, plan,
		securejoin.WithLimits(generousLimits()))
	if err != nil {
		t.Fatalf("batch with per-item errors should return nil batch error, got %v", err)
	}
	if !res.Completed {
		t.Fatalf("per-item failures must not stop the batch: %v", res.Err)
	}

	ok := entryByID(t, res, "ok")
	if ok.Code != securejoin.CodeOK || string(ok.Content) != "present\n" {
		t.Errorf("ok sibling broken: %+v", ok)
	}

	missing := entryByID(t, res, "missing")
	if missing.Code != securejoin.CodeNotFound {
		t.Errorf("missing: code=%q want %q (err=%v)", missing.Code, securejoin.CodeNotFound, missing.Err)
	}
	if missing.Path != "missing.txt" {
		t.Errorf("missing Path=%q, want safe relative position", missing.Path)
	}
	if missing.Err == nil || !errors.Is(missing.Err, syscall.ENOENT) {
		t.Errorf("missing entry should wrap ENOENT, got %v", missing.Err)
	}

	dirEntry := entryByID(t, res, "dir")
	if dirEntry.Code != securejoin.CodeNotRegular {
		t.Errorf("directory: code=%q want %q (msg=%s)", dirEntry.Code, securejoin.CodeNotRegular, dirEntry.Message)
	}

	notDir := entryByID(t, res, "notdir")
	if notDir.Code != securejoin.CodeNotFound {
		t.Errorf("afile/child: code=%q want %q (ENOTDIR counts as not found)", notDir.Code, securejoin.CodeNotFound)
	}

	if os.Geteuid() != 0 {
		noPerm := entryByID(t, res, "noperm")
		if noPerm.Code != securejoin.CodePermission {
			t.Errorf("noperm: code=%q want %q (msg=%s)", noPerm.Code, securejoin.CodePermission, noPerm.Message)
		}
	}
}

// TestScanBatch_RootOpenFailureHasNoEntries checks the root-open gate and
// that no absolute workstation path is serialized into the audit error.
func TestScanBatch_RootOpenFailureHasNoEntries(t *testing.T) {
	dir := t.TempDir()
	missingRoot := filepath.Join(dir, "no-such-root")
	plan := planWith(item("x", "rule.txt"))

	res, err := securejoin.ScanBatch(context.Background(), missingRoot, plan,
		securejoin.WithLimits(generousLimits()))
	if err == nil {
		t.Fatal("expected error for missing root")
	}
	if res == nil {
		t.Fatal("expected non-nil result even on root open failure")
	}
	if len(res.Entries) != 0 {
		t.Fatalf("root open failure must produce no entries, got %d", len(res.Entries))
	}
	if res.Err == nil || res.Err.Code != securejoin.CodeRootOpen {
		t.Fatalf("result error = %+v, want code %q", res.Err, securejoin.CodeRootOpen)
	}
	if !errors.Is(err, syscall.ENOENT) {
		t.Errorf("root error should wrap ENOENT, got %v", err)
	}
	if strings.Contains(res.Err.Error(), missingRoot) {
		t.Errorf("BatchError.Error() leaks absolute root: %s", res.Err.Error())
	}
	data, _ := json.Marshal(res)
	if strings.Contains(string(data), missingRoot) {
		t.Errorf("audit JSON leaks absolute root path:\n%s", data)
	}

	// Opening a regular file as the root also fails cleanly.
	fileRoot := filepath.Join(dir, "i-am-a-file")
	writeRule(t, dir, "i-am-a-file", "x")
	res2, err2 := securejoin.ScanBatch(context.Background(), fileRoot, plan)
	if err2 == nil || res2 == nil || len(res2.Entries) != 0 {
		t.Fatalf("file-as-root: err=%v res=%+v", err2, res2)
	}
	if res2.Err.Code != securejoin.CodeRootOpen {
		t.Errorf("file-as-root code=%q want %q", res2.Err.Code, securejoin.CodeRootOpen)
	}
	if strings.Contains(string(mustMarshal(t, res2)), fileRoot) {
		t.Errorf("file-as-root audit JSON leaks absolute path")
	}

	// An injected opener failure is surfaced and the opener was used once.
	op := &spyOpener{failErr: errors.New("opener down")}
	res3, err3 := securejoin.ScanBatch(context.Background(), dir, plan,
		securejoin.WithRootOpener(op))
	if err3 == nil || res3.Err.Code != securejoin.CodeRootOpen {
		t.Fatalf("opener failure: err=%v res=%+v", err3, res3)
	}
	if op.openCount() != 1 {
		t.Errorf("opener calls=%d want 1", op.openCount())
	}
}

// TestScanBatch_InvalidPlanGate validates fields and the item quota before
// the root opener is invoked, and produces no entries.
func TestScanBatch_InvalidPlanGate(t *testing.T) {
	dir := t.TempDir()
	cases := []struct {
		name     string
		plan     securejoin.BatchPlan
		limits   securejoin.BatchLimits
		wantCode securejoin.ErrorCode
	}{
		{
			name:     "empty plan",
			plan:     securejoin.BatchPlan{},
			limits:   generousLimits(),
			wantCode: securejoin.CodeInvalidPlan,
		},
		{
			name:     "empty ID",
			plan:     planWith(item("", "rule.txt")),
			limits:   generousLimits(),
			wantCode: securejoin.CodeInvalidPlan,
		},
		{
			name:     "empty name",
			plan:     planWith(item("id", "")),
			limits:   generousLimits(),
			wantCode: securejoin.CodeInvalidPlan,
		},
		{
			name:     "absolute name",
			plan:     planWith(item("id", "/etc/passwd")),
			limits:   generousLimits(),
			wantCode: securejoin.CodeInvalidPlan,
		},
		{
			name:     "escaping dotdot",
			plan:     planWith(item("id", "../outside.txt")),
			limits:   generousLimits(),
			wantCode: securejoin.CodeInvalidPlan,
		},
		{
			name: "item quota exceeded",
			plan: planWith(item("a", "a.txt"), item("b", "b.txt"), item("c", "c.txt")),
			limits: securejoin.BatchLimits{
				MaxItems: 2, MaxFileBytes: 1 << 20, MaxBatchBytes: 1 << 20,
			},
			wantCode: securejoin.CodeBatchItemQuota,
		},
		{
			name: "negative limits",
			plan: planWith(item("a", "a.txt")),
			limits: securejoin.BatchLimits{
				MaxItems: -1, MaxFileBytes: 1 << 20, MaxBatchBytes: 1 << 20,
			},
			wantCode: securejoin.CodeInvalidLimits,
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			op := &spyOpener{}
			res, err := securejoin.ScanBatch(context.Background(), dir, tc.plan,
				securejoin.WithLimits(tc.limits), securejoin.WithRootOpener(op))
			if err == nil {
				t.Fatal("expected validation error")
			}
			if res == nil {
				t.Fatal("expected non-nil result")
			}
			if len(res.Entries) != 0 {
				t.Errorf("gate failure must yield no entries, got %d", len(res.Entries))
			}
			if res.Err == nil || res.Err.Code != tc.wantCode {
				t.Errorf("code=%v want %q (err=%v)", res.Err, tc.wantCode, err)
			}
			if op.openCount() != 0 {
				t.Errorf("root opener must not be called before plan validation; calls=%d", op.openCount())
			}
			data := mustMarshal(t, res)
			if strings.Contains(string(data), "/etc/passwd") {
				t.Errorf("audit JSON must not serialize the unsafe absolute name: %s", data)
			}
		})
	}
}

// TestScanBatch_PerFileLimit checks the per-file byte quota with exact
// boundary and overflow cases, and confirms sibling entries still succeed.
func TestScanBatch_PerFileLimit(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "exact.txt", "12345678")            // exactly 8 bytes
	writeRule(t, dir, "small.txt", "abc")                 // 3 bytes
	writeRule(t, dir, "big.txt", strings.Repeat("x", 64)) // 64 bytes

	plan := planWith(
		item("exact", "exact.txt"),
		item("small", "small.txt"),
		item("big", "big.txt"),
	)
	limits := securejoin.BatchLimits{MaxItems: 16, MaxFileBytes: 8, MaxBatchBytes: 1 << 20}
	res, err := securejoin.ScanBatch(context.Background(), dir, plan, securejoin.WithLimits(limits))
	if err != nil {
		t.Fatalf("per-file quota is item-level: %v", err)
	}
	if !res.Completed {
		t.Fatalf("batch should complete with item errors: %v", res.Err)
	}

	exact := entryByID(t, res, "exact")
	if exact.Code != securejoin.CodeOK || exact.BytesRead != 8 {
		t.Errorf("exact-limit file: code=%s bytes=%d", exact.Code, exact.BytesRead)
	}
	small := entryByID(t, res, "small")
	if small.Code != securejoin.CodeOK || small.BytesRead != 3 || string(small.Content) != "abc" {
		t.Errorf("small file broken: %+v", small)
	}
	big := entryByID(t, res, "big")
	if big.Code != securejoin.CodeTooLarge {
		t.Errorf("big: code=%q want %q", big.Code, securejoin.CodeTooLarge)
	}
	// The scanner reads one extra byte past the limit to detect overflow;
	// billing counts the actual bytes read.
	if big.BytesRead != 9 {
		t.Errorf("big BytesRead=%d, want 9 (limit+1 probe)", big.BytesRead)
	}
	if len(big.Content) != 0 {
		t.Errorf("over-limit entry must not retain payload content, got %d bytes", len(big.Content))
	}
	if res.BytesRead != 8+3+9 {
		t.Errorf("total billed bytes=%d want %d", res.BytesRead, 8+3+9)
	}
}

// TestScanBatch_BatchByteQuotaMeterDouble uses the interface meter double to
// script whole-batch quota exhaustion and verifies actual-read billing,
// the triggering entry and explicit not-started records.
func TestScanBatch_BatchByteQuotaMeterDouble(t *testing.T) {
	t.Run("trigger on first entry", func(t *testing.T) {
		dir := t.TempDir()
		writeRule(t, dir, "q0.txt", strings.Repeat("0", 20))
		writeRule(t, dir, "q1.txt", "second")
		writeRule(t, dir, "q2.txt", "third")

		meter := newScriptMeter()
		meter.failAfter = 10
		meter.failErr = errScriptedQuota

		plan := planWith(item("q0", "q0.txt"), item("q1", "q1.txt"), item("q2", "q2.txt"))
		res, err := securejoin.ScanBatch(context.Background(), dir, plan,
			securejoin.WithLimits(securejoin.BatchLimits{MaxItems: 16, MaxFileBytes: 1 << 20}),
			securejoin.WithMeter(meter))
		if err == nil || !errors.Is(err, securejoin.ErrBatchByteQuota) {
			t.Fatalf("expected batch quota error wrapping sentinel, got err=%v", err)
		}
		if res.Completed || res.Err.Code != securejoin.CodeBatchByteQuota {
			t.Fatalf("unexpected result completion=%v err=%+v", res.Completed, res.Err)
		}
		e0 := entryByID(t, res, "q0")
		if e0.Code != securejoin.CodeBatchByteQuota || e0.Status != securejoin.EntryFailed {
			t.Errorf("trigger entry: status=%s code=%s", e0.Status, e0.Code)
		}
		if e0.Err == nil || !errors.Is(e0.Err, errScriptedQuota) {
			t.Errorf("trigger entry should wrap meter double error: %v", e0.Err)
		}
		for _, id := range []string{"q1", "q2"} {
			e := entryByID(t, res, id)
			if e.Status != securejoin.EntrySkipped || e.Code != securejoin.CodeBatchByteQuota {
				t.Errorf("%s: status=%s code=%s, want skipped/batch_byte_quota", id, e.Status, e.Code)
			}
		}
		if got := meter.chargeRecords(); !reflect.DeepEqual(got, []int64{20}) {
			t.Errorf("meter charges=%v want [20]", got)
		}
		if meter.Total() != 20 || res.BytesRead != 20 {
			t.Errorf("billing mismatch meter=%d result=%d", meter.Total(), res.BytesRead)
		}
	})

	t.Run("prior complete results retained", func(t *testing.T) {
		dir := t.TempDir()
		writeRule(t, dir, "ok0.txt", "aaaaa")                  // 5 bytes
		writeRule(t, dir, "big1.txt", strings.Repeat("B", 20)) // 20 bytes
		writeRule(t, dir, "ok2.txt", "after")

		meter := newScriptMeter()
		meter.failAfter = 10
		plan := planWith(item("ok0", "ok0.txt"), item("big1", "big1.txt"), item("ok2", "ok2.txt"))
		res, err := securejoin.ScanBatch(context.Background(), dir, plan,
			securejoin.WithLimits(securejoin.BatchLimits{MaxItems: 16, MaxFileBytes: 1 << 20}),
			securejoin.WithMeter(meter))
		if err == nil {
			t.Fatal("expected quota stop error")
		}
		ok0 := entryByID(t, res, "ok0")
		if ok0.Code != securejoin.CodeOK || string(ok0.Content) != "aaaaa" {
			t.Errorf("prior complete result must be retained: %+v", ok0)
		}
		big1 := entryByID(t, res, "big1")
		if big1.Code != securejoin.CodeBatchByteQuota {
			t.Errorf("big1 code=%s", big1.Code)
		}
		ok2 := entryByID(t, res, "ok2")
		if ok2.Status != securejoin.EntrySkipped {
			t.Errorf("ok2 should be skipped, got status=%s code=%s", ok2.Status, ok2.Code)
		}
		if got := meter.chargeRecords(); !reflect.DeepEqual(got, []int64{5, 20}) {
			t.Errorf("meter charges=%v want [5 20]", got)
		}
		if res.BytesRead != 25 {
			t.Errorf("BytesRead=%d want 25", res.BytesRead)
		}
	})
}

// TestScanBatch_OwnedRootClosedViaOpenerDouble proves the path-based entry
// closes the handle it opened on success and on early stop.
func TestScanBatch_OwnedRootClosedViaOpenerDouble(t *testing.T) {
	t.Run("success closes once", func(t *testing.T) {
		dir := t.TempDir()
		writeRule(t, dir, "a.txt", "a")
		writeRule(t, dir, "b.txt", "bb")
		op := &spyOpener{}
		res, err := securejoin.ScanBatch(context.Background(), dir,
			planWith(item("a", "a.txt"), item("b", "b.txt")),
			securejoin.WithRootOpener(op), securejoin.WithLimits(generousLimits()))
		if err != nil {
			t.Fatalf("ScanBatch: %v", err)
		}
		if len(res.Entries) != 2 {
			t.Fatalf("entries=%d", len(res.Entries))
		}
		if op.openCount() != 1 {
			t.Fatalf("opener calls=%d want 1", op.openCount())
		}
		spy := op.spyRoot()
		if spy == nil {
			t.Fatal("opener did not return a spy handle")
		}
		if spy.closeCount() != 1 {
			t.Errorf("internally opened root close count=%d, want exactly 1", spy.closeCount())
		}
	})

	t.Run("cancellation still closes", func(t *testing.T) {
		dir := t.TempDir()
		for _, n := range []string{"a.txt", "b.txt", "c.txt"} {
			writeRule(t, dir, n, "body-"+n)
		}
		ctx, cancel := context.WithCancel(context.Background())
		op := &spyOpener{}
		obs := &observerFunc{done: func(i int, _ securejoin.BatchEntry) {
			if i == 0 {
				cancel()
			}
		}}
		res, err := securejoin.ScanBatch(ctx, dir,
			planWith(item("a", "a.txt"), item("b", "b.txt"), item("c", "c.txt")),
			securejoin.WithRootOpener(op), securejoin.WithObserver(obs),
			securejoin.WithLimits(generousLimits()))
		if err == nil || !errors.Is(err, context.Canceled) {
			t.Fatalf("expected context.Canceled, got err=%v res=%+v", err, res)
		}
		if op.openCount() != 1 {
			t.Fatalf("opener calls=%d want 1", op.openCount())
		}
		if spy := op.spyRoot(); spy == nil || spy.closeCount() != 1 {
			t.Errorf("root must be closed on cancellation path; spy=%v", spy)
		}
		if e0 := entryByID(t, res, "a"); e0.Code != securejoin.CodeOK {
			t.Errorf("first completed entry lost: %+v", e0)
		}
		if e1 := entryByID(t, res, "b"); e1.Code != securejoin.CodeCanceledBeforeStart {
			t.Errorf("b code=%s want canceled_before_start", e1.Code)
		}
	})
}

// TestScanBatchInRoot_BorrowedHandleNotClosed proves the borrowed-handle
// entry never closes the caller's root, and accepts a plain *os.Root.
func TestScanBatchInRoot_BorrowedHandleNotClosed(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "r1.txt", "one")
	writeRule(t, dir, "r2.txt", "two")
	plan := planWith(item("r1", "r1.txt"), item("r2", "r2.txt"))

	t.Run("spy wrapper records no close", func(t *testing.T) {
		spy := newCloseSpyRoot(t, dir)
		t.Cleanup(func() { _ = spy.Close() })

		res, err := securejoin.ScanBatchInRoot(context.Background(), spy, plan,
			securejoin.WithLimits(generousLimits()))
		if err != nil {
			t.Fatalf("ScanBatchInRoot: %v", err)
		}
		if len(res.Entries) != 2 || res.Entries[0].Code != securejoin.CodeOK {
			t.Fatalf("unexpected result: %+v", res.Entries)
		}
		if spy.closeCount() != 0 {
			t.Errorf("scanner closed borrowed root %d times; caller owns it", spy.closeCount())
		}
	})

	t.Run("plain os.Root is accepted", func(t *testing.T) {
		root, err := os.OpenRoot(dir)
		if err != nil {
			t.Fatalf("os.OpenRoot: %v", err)
		}
		t.Cleanup(func() { _ = root.Close() })

		// *os.Root satisfies securejoin.RootHandle.
		var handle securejoin.RootHandle = root
		res, err := securejoin.ScanBatchInRoot(context.Background(), handle, plan,
			securejoin.WithLimits(generousLimits()))
		if err != nil {
			t.Fatalf("ScanBatchInRoot with *os.Root: %v", err)
		}
		if res.Entries[1].SHA256 != sha256Hex("two") {
			t.Errorf("plain os.Root read mismatch: %+v", res.Entries[1])
		}
	})

	t.Run("nil handle is a batch error", func(t *testing.T) {
		res, err := securejoin.ScanBatchInRoot(context.Background(), nil, plan)
		if err == nil || res.Err.Code != securejoin.CodeRootOpen {
			t.Fatalf("nil handle: err=%v res=%+v", err, res)
		}
		if len(res.Entries) != 0 {
			t.Errorf("nil handle must yield no entries")
		}
	})
}

// TestScanBatch_Cancellation distinguishes pre-start cancellation from
// mid-read interruption and preserves completed prefix results.
func TestScanBatch_Cancellation(t *testing.T) {
	t.Run("already canceled before start", func(t *testing.T) {
		dir := t.TempDir()
		for _, n := range []string{"a.txt", "b.txt", "c.txt"} {
			writeRule(t, dir, n, "body-"+n)
		}
		spy := newCloseSpyRoot(t, dir)
		t.Cleanup(func() { _ = spy.Close() })

		ctx, cancel := context.WithCancel(context.Background())
		cancel()
		plan := planWith(item("a", "a.txt"), item("b", "b.txt"), item("c", "c.txt"))

		res, err := securejoin.ScanBatchInRoot(ctx, spy, plan,
			securejoin.WithLimits(generousLimits()))
		if err == nil || !errors.Is(err, context.Canceled) {
			t.Fatalf("expected context.Canceled, got %v", err)
		}
		if res.Completed || res.Err.Code != securejoin.CodeCanceled {
			t.Fatalf("completed=%v err=%+v", res.Completed, res.Err)
		}
		if len(res.Entries) != 3 {
			t.Fatalf("roster should cover all items, got %d", len(res.Entries))
		}
		for _, e := range res.Entries {
			if e.Status != securejoin.EntryCanceled || e.Code != securejoin.CodeCanceledBeforeStart {
				t.Errorf("%s: status=%s code=%s, want canceled/before_start", e.ID, e.Status, e.Code)
			}
			if len(e.Content) != 0 {
				t.Errorf("%s: no content expected for unstarted item", e.ID)
			}
		}
		if spy.closeCount() != 0 {
			t.Errorf("borrowed root must remain caller-managed; closes=%d", spy.closeCount())
		}
	})

	t.Run("cancel between items keeps completed prefix", func(t *testing.T) {
		dir := t.TempDir()
		writeRule(t, dir, "a.txt", "first-complete")
		writeRule(t, dir, "b.txt", "second-not-started")
		writeRule(t, dir, "c.txt", "third-not-started")
		spy := newCloseSpyRoot(t, dir)
		t.Cleanup(func() { _ = spy.Close() })

		ctx, cancel := context.WithCancel(context.Background())
		obs := &observerFunc{done: func(i int, _ securejoin.BatchEntry) {
			if i == 0 {
				cancel()
			}
		}}
		plan := planWith(item("a", "a.txt"), item("b", "b.txt"), item("c", "c.txt"))
		res, err := securejoin.ScanBatchInRoot(ctx, spy, plan,
			securejoin.WithObserver(obs), securejoin.WithLimits(generousLimits()))
		if err == nil || !errors.Is(err, context.Canceled) {
			t.Fatalf("expected context.Canceled, got %v", err)
		}
		a := entryByID(t, res, "a")
		if a.Code != securejoin.CodeOK || string(a.Content) != "first-complete" {
			t.Errorf("completed prefix entry lost: %+v", a)
		}
		for _, id := range []string{"b", "c"} {
			e := entryByID(t, res, id)
			if e.Code != securejoin.CodeCanceledBeforeStart {
				t.Errorf("%s code=%s want canceled_before_start", id, e.Code)
			}
		}
	})

	t.Run("cancel during read is distinct from not started", func(t *testing.T) {
		dir := t.TempDir()
		writeRule(t, dir, "before.txt", "before")
		writeRule(t, dir, "big.txt", string(bytes.Repeat([]byte("Z"), 128*1024)))
		writeRule(t, dir, "after.txt", "after")

		ctx, cancel := context.WithCancel(context.Background())
		meter := newScriptMeter()
		meter.chargeHook = func(n int64) {
			if n >= int64(testChunkSize) {
				cancel()
			}
		}
		op := &spyOpener{}
		plan := planWith(item("before", "before.txt"), item("big", "big.txt"), item("after", "after.txt"))
		res, err := securejoin.ScanBatch(ctx, dir, plan,
			securejoin.WithMeter(meter), securejoin.WithRootOpener(op),
			securejoin.WithLimits(securejoin.BatchLimits{MaxItems: 16, MaxFileBytes: 1 << 20}))
		if err == nil || !errors.Is(err, context.Canceled) {
			t.Fatalf("expected context.Canceled, got err=%v", err)
		}
		before := entryByID(t, res, "before")
		if before.Code != securejoin.CodeOK || before.BytesRead != int64(len("before")) {
			t.Errorf("prefix entry broken: %+v", before)
		}
		big := entryByID(t, res, "big")
		if big.Status != securejoin.EntryCanceled || big.Code != securejoin.CodeCanceledDuringRead {
			t.Errorf("interrupted entry: status=%s code=%s want canceled/during_read", big.Status, big.Code)
		}
		if big.BytesRead != testChunkSize {
			t.Errorf("interrupted BytesRead=%d want %d (one chunk)", big.BytesRead, testChunkSize)
		}
		if len(big.Content) != 0 {
			t.Errorf("interrupted entry should not expose partial content")
		}
		after := entryByID(t, res, "after")
		if after.Code != securejoin.CodeCanceledBeforeStart {
			t.Errorf("after code=%s want canceled_before_start", after.Code)
		}
		if charges := meter.chargeRecords(); len(charges) != 2 || charges[0] != int64(len("before")) || charges[1] != testChunkSize {
			t.Errorf("meter charges=%v want [%d %d]", charges, len("before"), testChunkSize)
		}
		if res.BytesRead != int64(len("before"))+testChunkSize {
			t.Errorf("result BytesRead=%d", res.BytesRead)
		}
		if spy := op.spyRoot(); spy == nil || spy.closeCount() != 1 {
			t.Errorf("owned root must close after cancellation; spy=%v", spy)
		}
	})
}

// TestBatchAuditJSONContainsOnlySafeRelativePaths serializes a mixed result
// and asserts no absolute workstation directory appears in the audit JSON.
func TestBatchAuditJSONContainsOnlySafeRelativePaths(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "ok.txt", "rule-body\n")
	if err := os.Mkdir(filepath.Join(dir, "direntry"), 0o755); err != nil {
		t.Fatal(err)
	}
	plan := planWith(
		item("ok", "ok.txt"),
		item("missing", "missing.txt"),
		item("dir", "direntry"),
	)
	res, err := securejoin.ScanBatch(context.Background(), dir, plan,
		securejoin.WithLimits(generousLimits()))
	if err != nil {
		t.Fatalf("ScanBatch: %v", err)
	}
	data := mustMarshal(t, res)
	text := string(data)
	if strings.Contains(text, dir) {
		t.Fatalf("absolute root %q leaked into audit JSON:\n%s", dir, data)
	}
	for _, want := range []string{
		`"code":"ok"`,
		`"code":"not_found"`,
		`"path":"missing.txt"`,
		`"code":"not_regular_file"`,
		`"path":"direntry"`,
	} {
		if !strings.Contains(text, want) {
			t.Errorf("audit JSON missing %s\nfull: %s", want, data)
		}
	}

	// Each entry must independently serialize safely.
	for _, e := range res.Entries {
		ed := mustMarshal(t, e)
		if strings.Contains(string(ed), dir) {
			t.Errorf("entry %s JSON leaks root: %s", e.ID, ed)
		}
	}
}

// TestVFSAdapterDrivesCanonicalIdentity wires the existing VFS interface
// (through a recording double) into canonical identity derivation and
// confirms a symlink alias is canonically resolved while reads still go
// through os.Root with the caller name.
func TestVFSAdapterDrivesCanonicalIdentity(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "rules/a.txt", "rule-a-body")
	if err := os.Symlink("rules/a.txt", filepath.Join(dir, "alias.txt")); err != nil {
		t.Skipf("symlinks unsupported: %v", err)
	}
	vfs := &recordingVFS{}
	plan := planWith(item("real", "rules/a.txt"), item("alias", "alias.txt"))

	res, err := securejoin.ScanBatch(context.Background(), dir, plan,
		securejoin.WithVFS(vfs), securejoin.WithLimits(generousLimits()))
	if err != nil {
		t.Fatalf("ScanBatch with recording VFS: %v", err)
	}
	if len(res.Entries) != 2 {
		t.Fatalf("entries=%d", len(res.Entries))
	}
	real := entryByID(t, res, "real")
	alias := entryByID(t, res, "alias")
	if real.Code != securejoin.CodeOK || alias.Code != securejoin.CodeOK {
		t.Fatalf("entries not OK: real=%+v alias=%+v", real, alias)
	}
	if real.Canonical != "rules/a.txt" {
		t.Errorf("real canonical=%q", real.Canonical)
	}
	if alias.Canonical != "rules/a.txt" {
		t.Errorf("alias canonical=%q want rules/a.txt (VFS adapter must evaluate symlink)", alias.Canonical)
	}
	if alias.Name != "alias.txt" || alias.Path != "alias.txt" {
		t.Errorf("alias identity echo lost: Name=%q Path=%q", alias.Name, alias.Path)
	}
	if string(alias.Content) != "rule-a-body" {
		t.Errorf("os.Root read via caller name returned %q", alias.Content)
	}
	if vfs.readlinkCalls() == 0 {
		t.Error("recording VFS double never saw Readlink; canonical identity did not use the VFS adapter")
	}
}

// TestLegacySecureJoinBehaviorPreserved guards the old SecureJoin /
// SecureJoinVFS series that other callers keep using.
func TestLegacySecureJoinBehaviorPreserved(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "sample.txt", "audit")
	expected := filepath.Join(dir, "sample.txt")

	got, err := securejoin.SecureJoin(dir, "sample.txt")
	if err != nil {
		t.Fatalf("SecureJoin: %v", err)
	}
	if got != expected {
		t.Errorf("SecureJoin = %q, want %q", got, expected)
	}

	gotVFS, err := securejoin.SecureJoinVFS(dir, "sample.txt", nil)
	if err != nil || gotVFS != expected {
		t.Errorf("SecureJoinVFS(nil) = %q, %v; want %q", gotVFS, err, expected)
	}

	// Lexical ".." handling inside the joined path is unchanged.
	gotDotDot, err := securejoin.SecureJoin(dir, "rules/../sample.txt")
	if err != nil {
		t.Fatalf("SecureJoin with in-root ..: %v", err)
	}
	if gotDotDot != expected {
		t.Errorf("SecureJoin(rules/../sample.txt) = %q, want %q", gotDotDot, expected)
	}

	// Roots containing ".." are still rejected.
	badRoot := dir + string(os.PathSeparator) + ".." + string(os.PathSeparator) + "root"
	if _, err := securejoin.SecureJoin(badRoot, "sample.txt"); err == nil {
		t.Error("SecureJoin accepted a root containing '..'")
	}

	// The VFS adapter remains directly usable with a custom implementation.
	vfs := &recordingVFS{}
	gotCustom, err := securejoin.SecureJoinVFS(dir, "sample.txt", vfs)
	if err != nil || gotCustom != expected {
		t.Errorf("SecureJoinVFS(custom) = %q, %v; want %q", gotCustom, err, expected)
	}
}

// TestScanBatch_ContextDeadline ensures a deadline-exceeded context is also
// classified as cancellation rather than a generic read failure.
func TestScanBatch_ContextDeadline(t *testing.T) {
	dir := t.TempDir()
	writeRule(t, dir, "rule.txt", "body")
	ctx, cancel := context.WithTimeout(context.Background(), time.Nanosecond)
	defer cancel()
	time.Sleep(5 * time.Millisecond)

	res, err := securejoin.ScanBatch(ctx, dir, planWith(item("r", "rule.txt")),
		securejoin.WithLimits(generousLimits()))
	if err == nil {
		t.Fatal("expected deadline error")
	}
	e := res.Entries[0]
	if e.Code != securejoin.CodeCanceledBeforeStart && e.Code != securejoin.CodeCanceledDuringRead {
		t.Errorf("deadline entry code=%q, want a cancellation code", e.Code)
	}
}

// mustMarshal serializes v or fails the test.
func mustMarshal(t *testing.T, v any) []byte {
	t.Helper()
	data, err := json.Marshal(v)
	if err != nil {
		t.Fatalf("json.Marshal: %v", err)
	}
	return data
}
