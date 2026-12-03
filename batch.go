// SPDX-License-Identifier: BSD-3-Clause

// Copyright (C) 2026 SUSE LLC. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package securejoin

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
	"syscall"
)

// This file implements the read-only batch inspection entry point used by
// callers that stage a batch of rule texts in a single independent
// directory.
//
// The batch is fenced by a single [os.Root] handle for its whole lifetime:
// every actual file read is performed through that handle using an explicit
// relative name. The legacy [SecureJoinVFS] machinery (and thus the existing
// [VFS] adapter) is only used to derive the canonical slash-relative audit
// identity of each entry; it never performs the payload reads.
//
// Every planned item always produces exactly one [BatchEntry] record -- the
// scanner never deduplicates or merges entries based on identical content or
// a shared canonical name. The canonical name is merely a reconciliation key
// for the caller (see [BatchResult.CanonicalGroups]).

// readChunkSize is the chunk size used for metered file reads. It is small
// enough that cancellation is observed promptly and large enough to avoid
// per-read overhead.
const readChunkSize = 32 << 10 // 32 KiB

// BatchItem is one caller-provided rule-text entry in a [BatchPlan].
type BatchItem struct {
	// ID is the caller-assigned stable identifier for this entry. It is
	// echoed verbatim in the [BatchEntry] audit record and is the primary
	// reconciliation handle on the caller side.
	ID string

	// Name is the caller-provided relative path of the rule text inside
	// the batch root, using '/' separators (for example
	// "rules/rule-001.txt"). It must be non-empty, must not be absolute
	// and must not lexically escape the root. Lexically redundant
	// components (such as "a/../b") are cleaned before the root
	// operation; the original value is preserved in the audit record.
	Name string
}

// BatchPlan is the ordered set of rule texts to inspect as one batch. The
// order is preserved in [BatchResult.Entries].
type BatchPlan struct {
	Items []BatchItem
}

// BatchLimits are the quotas enforced while processing one batch. A zero
// value for a dimension means "unlimited" when [WithLimits] is used
// directly; the package-level entry points apply [DefaultBatchLimits] when
// no [WithLimits] option is supplied.
type BatchLimits struct {
	// MaxItems bounds the number of entries in the plan. This plan-level
	// quota is validated (together with every field) before the batch
	// root is opened.
	MaxItems int64

	// MaxFileBytes bounds the number of payload bytes read from any single
	// file. The read is capped at MaxFileBytes+1 bytes so an over-limit
	// file is detected deterministically.
	MaxFileBytes int64

	// MaxBatchBytes bounds the total number of payload bytes read across
	// the whole batch. Billing is based on the bytes actually returned by
	// file reads.
	MaxBatchBytes int64
}

// DefaultBatchLimits returns the conservative quotas applied by
// [ScanBatch] and [ScanBatchInRoot] when no [WithLimits] option is given.
func DefaultBatchLimits() BatchLimits {
	return BatchLimits{
		MaxItems:      4096,
		MaxFileBytes:  16 << 20, // 16 MiB per file
		MaxBatchBytes: 64 << 20, // 64 MiB per batch
	}
}

// ErrorCode is a stable, machine-readable category for a batch outcome. The
// string values are part of the audit record format and must not be changed
// casually.
type ErrorCode string

const (
	// CodeOK marks an entry that was read and verified as a regular file.
	CodeOK ErrorCode = "ok"

	// CodeInvalidPlan is a batch-level validation failure (empty plan,
	// empty ID/name, unsafe name). No entries are produced.
	CodeInvalidPlan ErrorCode = "invalid_plan"

	// CodeBatchItemQuota is a batch-level failure: the plan has more items
	// than [BatchLimits.MaxItems]. No entries are produced.
	CodeBatchItemQuota ErrorCode = "batch_item_quota_exceeded"

	// CodeInvalidLimits is returned when the supplied limits are negative.
	CodeInvalidLimits ErrorCode = "invalid_limits"

	// CodeRootOpen marks failure to open the batch root directory. No
	// entries are produced.
	CodeRootOpen ErrorCode = "root_open_failed"

	// CodeCanceled is the batch-level stop reason when the context was
	// canceled.
	CodeCanceled ErrorCode = "canceled"

	// CodeCanceledBeforeStart marks an entry that was never opened because
	// the batch context was already canceled (or became canceled between
	// items).
	CodeCanceledBeforeStart ErrorCode = "canceled_before_start"

	// CodeCanceledDuringRead marks the entry whose read was interrupted by
	// context cancellation. Some bytes may already have been read and are
	// accounted in [BatchEntry.BytesRead].
	CodeCanceledDuringRead ErrorCode = "canceled_during_read"

	// CodeNotFound means the named file (or a path component) does not
	// exist, or a component is not a directory.
	CodeNotFound ErrorCode = "not_found"

	// CodeNotRegular means the opened object is not a regular file
	// (directory, device, named pipe, socket, ...).
	CodeNotRegular ErrorCode = "not_regular_file"

	// CodePermission means the filesystem denied access.
	CodePermission ErrorCode = "permission_denied"

	// CodeSymlinkLoop means too many symlinks were encountered.
	CodeSymlinkLoop ErrorCode = "symlink_loop"

	// CodeTooLarge means a single file exceeds [BatchLimits.MaxFileBytes].
	CodeTooLarge ErrorCode = "file_too_large"

	// CodeBatchByteQuota marks the entry at which the whole-batch byte
	// quota (or an injected [ByteMeter]) rejected further accounting.
	// Remaining entries are recorded as skipped with the same code.
	CodeBatchByteQuota ErrorCode = "batch_byte_quota_exceeded"

	// CodeCanonicalIdentity means the legacy VFS/SecureJoin adapter could
	// not derive a canonical relative identity for the entry.
	CodeCanonicalIdentity ErrorCode = "canonical_identity_failed"

	// CodeOpenFailed is the catch-all category for root open failures of
	// individual entries.
	CodeOpenFailed ErrorCode = "open_failed"

	// CodeStatFailed means fstat on the opened file failed.
	CodeStatFailed ErrorCode = "stat_failed"

	// CodeReadFailed is the catch-all category for payload read failures.
	CodeReadFailed ErrorCode = "read_failed"
)

// EntryStatus is the coarse outcome of a single plan entry.
type EntryStatus string

const (
	// EntryOK means the file was read fully and passed the regular-file
	// check.
	EntryOK EntryStatus = "ok"
	// EntryFailed means the entry was attempted but failed (see
	// [BatchEntry.Code]).
	EntryFailed EntryStatus = "failed"
	// EntrySkipped means the entry was not attempted because the batch
	// stopped for a quota reason.
	EntrySkipped EntryStatus = "skipped"
	// EntryCanceled means the entry was not completed due to context
	// cancellation (see [BatchEntry.Code] for the stage).
	EntryCanceled EntryStatus = "canceled"
)

// BatchError is the categorized error attached to a [BatchEntry] or
// [BatchResult].
//
// The JSON representation only contains the stable [BatchError.Code], a
// safe slash-separated relative [BatchError.Path] (when the error is tied to
// a plan entry) and a sanitized [BatchError.Message]. The underlying cause
// is kept for [errors.Is]/[errors.As] but is never serialized; in
// particular the workstation's absolute batch root directory never appears
// in audit records.
type BatchError struct {
	// Code is the stable machine-readable category.
	Code ErrorCode `json:"code"`

	// Path is the safe slash-separated relative position inside the batch
	// root that the error refers to. It is empty for batch-level errors
	// that are not tied to one entry. It never contains an absolute
	// directory.
	Path string `json:"path,omitempty"`

	// Message is a sanitized, human-readable description without absolute
	// paths.
	Message string `json:"message,omitempty"`

	// cause is the underlying error (often an [os.PathError] chain). It is
	// not part of the audit serialization.
	cause error
}

func newBatchError(code ErrorCode, path, message string, cause error) *BatchError {
	return &BatchError{Code: code, Path: path, Message: message, cause: cause}
}

// Error implements error. The text is built only from safe fields and the
// leaf cause (for filesystem errors that leaf is an errno string, which
// carries no path).
func (e *BatchError) Error() string {
	var b strings.Builder
	b.WriteString("securejoin batch: ")
	b.WriteString(string(e.Code))
	if e.Path != "" {
		fmt.Fprintf(&b, " at %q", e.Path)
	}
	if e.Message != "" {
		b.WriteString(": ")
		b.WriteString(e.Message)
	}
	if leaf := leafCause(e.cause); leaf != nil {
		if reason := leaf.Error(); reason != "" && reason != e.Message {
			fmt.Fprintf(&b, " (%s)", reason)
		}
	}
	return b.String()
}

// Unwrap returns the underlying cause so that errors.Is/errors.As work
// through a [BatchError].
func (e *BatchError) Unwrap() error { return e.cause }

// leafCause unwraps the error chain to its deepest cause. For an
// [os.PathError] this is the underlying syscall errno, whose Error() text
// does not include any filesystem path.
func leafCause(err error) error {
	for err != nil {
		next := errors.Unwrap(err)
		if next == nil {
			return err
		}
		err = next
	}
	return nil
}

// Compile-time guarantee: the standard library root handle is accepted by
// [ScanBatchInRoot] as a borrowed [RootHandle].
var _ RootHandle = (*os.Root)(nil)

// RootHandle is the directory-fence handle used by the batch scanner.
// *[os.Root] satisfies this interface; tests and other adapters may supply
// a wrapper (for example to observe [RootHandle.Close] calls).
type RootHandle interface {
	// Name returns the name of the directory presented to the opener, as
	// documented for [os.Root.Name].
	Name() string

	// Lstat describes the named entry without following a final symlink.
	Lstat(name string) (os.FileInfo, error)

	// Open opens the named file for reading, relative to the root fence.
	Open(name string) (*os.File, error)

	// Close releases the handle. A borrowed handle must not be closed by
	// the scanner.
	Close() error
}

// RootOpener opens the batch root for the path-based entry point
// [ScanBatch]. The default implementation wraps [os.OpenRoot]. Test doubles
// can return close-observing wrappers around a real [os.Root].
type RootOpener interface {
	OpenRoot(rootPath string) (RootHandle, error)
}

// osRootOpener is the production [RootOpener].
type osRootOpener struct{}

func (osRootOpener) OpenRoot(rootPath string) (RootHandle, error) {
	root, err := os.OpenRoot(rootPath)
	if err != nil {
		return nil, err
	}
	return root, nil
}

// ByteMeter is the accounting seam for payload bytes actually read. The
// default meter enforces [BatchLimits.MaxBatchBytes]; callers and tests may
// inject a double to script quota behavior or audit billing.
//
// Implementations are used from a single scanning goroutine.
type ByteMeter interface {
	// Charge accounts n bytes that were actually returned by a file read.
	// Returning an error stops the batch with [CodeBatchByteQuota].
	Charge(n int64) error

	// Total returns the cumulative number of bytes charged.
	Total() int64
}

// ErrBatchByteQuota is the sentinel returned by the default meter when the
// configured whole-batch byte quota is exceeded.
var ErrBatchByteQuota = errors.New("batch byte quota exceeded")

// limitMeter is the default [ByteMeter] enforcing a total byte limit.
type limitMeter struct {
	limit int64
	used  int64
}

func (m *limitMeter) Charge(n int64) error {
	m.used += n
	if m.limit > 0 && m.used > m.limit {
		return ErrBatchByteQuota
	}
	return nil
}

func (m *limitMeter) Total() int64 { return m.used }

// BatchObserver receives synchronous callbacks around each item. Callbacks
// run on the scanning goroutine; a callback may cancel the context (for
// example from a test hook).
type BatchObserver interface {
	// ObserveItemStart is called before an item's canonical identity is
	// resolved and its file is opened.
	ObserveItemStart(index int, item BatchItem)

	// ObserveItemDone is called once the item's [BatchEntry] is finalized.
	ObserveItemDone(index int, entry BatchEntry)
}

// BatchOption configures a batch scan.
type BatchOption func(*batchConfig)

// batchConfig is the resolved configuration for one scan.
type batchConfig struct {
	limits   BatchLimits
	vfs      VFS
	meter    ByteMeter
	opener   RootOpener
	observer BatchObserver
}

// WithLimits sets the quotas for the batch. Pass a fully populated
// [BatchLimits]; zero dimensions mean unlimited.
func WithLimits(limits BatchLimits) BatchOption {
	return func(c *batchConfig) { c.limits = limits }
}

// WithVFS selects the [VFS] adapter used by the legacy SecureJoin machinery
// to derive canonical audit identity. A nil adapter uses the standard
// [os].* implementation (the same default as [SecureJoinVFS]).
func WithVFS(vfs VFS) BatchOption {
	return func(c *batchConfig) { c.vfs = vfs }
}

// WithMeter injects the [ByteMeter] used for actual-read accounting and
// whole-batch quota enforcement.
func WithMeter(meter ByteMeter) BatchOption {
	return func(c *batchConfig) { c.meter = meter }
}

// WithRootOpener overrides the root opener used by [ScanBatch]. This is
// primarily intended for interface-double tests (for example to observe
// that the internally opened root is closed).
func WithRootOpener(opener RootOpener) BatchOption {
	return func(c *batchConfig) { c.opener = opener }
}

// WithObserver installs an [BatchObserver] for progress hooks and test
// synchronization.
func WithObserver(observer BatchObserver) BatchOption {
	return func(c *batchConfig) { c.observer = observer }
}

func newBatchConfig(opts []BatchOption) (*batchConfig, *BatchError) {
	cfg := &batchConfig{
		limits: DefaultBatchLimits(),
		opener: osRootOpener{},
	}
	for _, opt := range opts {
		if opt != nil {
			opt(cfg)
		}
	}
	if cfg.limits.MaxItems < 0 || cfg.limits.MaxFileBytes < 0 || cfg.limits.MaxBatchBytes < 0 {
		return nil, newBatchError(CodeInvalidLimits, "", "batch limits must be non-negative", nil)
	}
	if cfg.vfs == nil {
		cfg.vfs = osVFS{}
	}
	if cfg.opener == nil {
		cfg.opener = osRootOpener{}
	}
	return cfg, nil
}

// BatchEntry is the audit record and evidence for one planned item. There
// is exactly one BatchEntry per [BatchItem], in plan order.
type BatchEntry struct {
	// Index is the item's zero-based position in [BatchPlan.Items].
	Index int `json:"index"`

	// ID is the caller-provided [BatchItem.ID], echoed for reconciliation.
	ID string `json:"id"`

	// Name is the caller-provided [BatchItem.Name] verbatim.
	Name string `json:"name"`

	// Canonical is the canonical slash-separated relative name inside the
	// batch root, derived through the legacy VFS/SecureJoin adapter
	// (symlink components are evaluated). It is the key used for in-batch
	// reconciliation; it is path-based and never a content hash. Distinct
	// caller names may share the same Canonical (for example a symlink
	// alias), but each item still gets its own record.
	Canonical string `json:"canonical"`

	// Path is the sanitized slash-separated relative position actually
	// used for the root operation and for error reporting. It is always
	// relative to the batch root and never contains the workstation's
	// absolute directory.
	Path string `json:"path"`

	// Status is the coarse outcome.
	Status EntryStatus `json:"status"`

	// Code is the stable category, including cancellation stage and quota
	// reasons.
	Code ErrorCode `json:"code"`

	// Message is a sanitized description for non-OK entries.
	Message string `json:"message,omitempty"`

	// Size is the regular-file size reported by fstat after opening.
	Size int64 `json:"size,omitempty"`

	// BytesRead is the number of payload bytes actually read for this
	// entry (including bytes read before a limit or cancellation stopped
	// the read).
	BytesRead int64 `json:"bytes_read,omitempty"`

	// SHA256 is the hex-encoded SHA-256 digest of the fully read payload,
	// present only for [EntryOK] entries. It is evidence, not an identity
	// key: identical content never causes records to be merged.
	SHA256 string `json:"sha256,omitempty"`

	// Content is the fully read rule text for [EntryOK] entries, bounded
	// by the per-file limit. It is base64-encoded when serialized as JSON.
	Content []byte `json:"content,omitempty"`

	// Err is the categorized failure for non-OK entries. Its JSON form is
	// safe to serialize (see [BatchError]).
	Err *BatchError `json:"error,omitempty"`
}

// BatchResult is the complete, order-preserving outcome of a batch scan.
type BatchResult struct {
	// Entries contains exactly one record per planned item once the plan
	// has passed validation and the root has been acquired. When the
	// batch-level gate fails (invalid plan/quota) or the root cannot be
	// opened, Entries is empty.
	Entries []BatchEntry `json:"entries"`

	// BytesRead is the total number of payload bytes actually read across
	// all entries (the batch billing total).
	BytesRead int64 `json:"bytes_read"`

	// Completed reports whether every planned item reached a terminal
	// outcome (success or an item-level failure). It is false when the
	// batch was stopped early by cancellation or the batch byte quota.
	Completed bool `json:"completed"`

	// Err is the batch-level termination cause for gate failures and
	// early stops (cancellation, batch quota). Per-item failures are
	// carried on the corresponding [BatchEntry].
	Err *BatchError `json:"error,omitempty"`
}

// CanonicalGroups returns a map from canonical relative name to the indices
// of the entries sharing it. This is a reconciliation convenience only: the
// scanner itself never merges or deduplicates entries, so callers can still
// see every caller-provided ID and name.
func (r *BatchResult) CanonicalGroups() map[string][]int {
	groups := make(map[string][]int)
	for i := range r.Entries {
		key := r.Entries[i].Canonical
		groups[key] = append(groups[key], i)
	}
	return groups
}

// ScanBatch runs one read-only inspection batch against the rule directory
// named by rootPath. It opens the directory with [os.OpenRoot] (through the
// configured [RootOpener]) and always closes the handle it opened before
// returning, on every outcome.
//
// Plan fields and the item-count quota are validated before the root is
// opened. Per-file and whole-batch byte limits are enforced while reading,
// billed by actual bytes read. The returned [BatchResult] is always
// non-nil; the returned error is non-nil exactly when the batch did not run
// to completion as a whole (validation/root failure, cancellation or batch
// quota stop). Individual missing or unreadable files are reported on
// their own [BatchEntry] and do not fail the call.
func ScanBatch(ctx context.Context, rootPath string, plan BatchPlan, opts ...BatchOption) (*BatchResult, error) {
	if ctx == nil {
		ctx = context.Background()
	}
	cfg, cfgErr := newBatchConfig(opts)
	if cfgErr != nil {
		return &BatchResult{Entries: []BatchEntry{}, Err: cfgErr}, cfgErr
	}
	if batchErr := validatePlan(plan, cfg.limits); batchErr != nil {
		res := &BatchResult{Entries: []BatchEntry{}, Err: batchErr}
		return res, batchErr
	}

	handle, err := cfg.opener.OpenRoot(rootPath)
	if err != nil {
		batchErr := rootOpenBatchError(err)
		res := &BatchResult{Entries: []BatchEntry{}, Err: batchErr}
		return res, batchErr
	}
	if handle == nil {
		batchErr := newBatchError(CodeRootOpen, "", "root opener returned a nil handle", err)
		res := &BatchResult{Entries: []BatchEntry{}, Err: batchErr}
		return res, batchErr
	}
	// The handle was opened by this call (or by an injected opener acting
	// on its behalf): close it on every return path.
	defer func() { _ = handle.Close() }()

	return runBatch(ctx, cfg, handle, rootPath, plan)
}

// ScanBatchInRoot runs one read-only inspection batch using a borrowed
// directory-fence handle. A *[os.Root] satisfies [RootHandle]; the caller
// retains ownership of the handle and is responsible for closing it --
// this function never calls [RootHandle.Close].
//
// The canonical identity adapter uses [RootHandle.Name] as the VFS root
// path; callers are encouraged to open the root with an absolute path so
// that canonical resolution is independent of the process working
// directory (matching the [SecureJoin] path semantics).
//
// The semantics and return convention are otherwise identical to
// [ScanBatch].
func ScanBatchInRoot(ctx context.Context, root RootHandle, plan BatchPlan, opts ...BatchOption) (*BatchResult, error) {
	if ctx == nil {
		ctx = context.Background()
	}
	cfg, cfgErr := newBatchConfig(opts)
	if cfgErr != nil {
		return &BatchResult{Entries: []BatchEntry{}, Err: cfgErr}, cfgErr
	}
	if batchErr := validatePlan(plan, cfg.limits); batchErr != nil {
		res := &BatchResult{Entries: []BatchEntry{}, Err: batchErr}
		return res, batchErr
	}
	if root == nil {
		batchErr := newBatchError(CodeRootOpen, "", "borrowed root handle is nil", nil)
		res := &BatchResult{Entries: []BatchEntry{}, Err: batchErr}
		return res, batchErr
	}
	// Borrowed handle: do not close.
	return runBatch(ctx, cfg, root, root.Name(), plan)
}

// validatePlan performs the pre-open gate: every plan field must be well
// formed and the item count must fit the configured quota.
func validatePlan(plan BatchPlan, limits BatchLimits) *BatchError {
	if len(plan.Items) == 0 {
		return newBatchError(CodeInvalidPlan, "", "batch plan contains no items", nil)
	}
	if limits.MaxItems > 0 && int64(len(plan.Items)) > limits.MaxItems {
		return newBatchError(CodeBatchItemQuota, "",
			fmt.Sprintf("batch plan has %d items, exceeding MaxItems=%d", len(plan.Items), limits.MaxItems), nil)
	}
	for i, item := range plan.Items {
		if item.ID == "" {
			return newBatchError(CodeInvalidPlan, "", fmt.Sprintf("item %d has an empty ID", i), nil)
		}
		if _, err := cleanRelativeName(item.Name); err != nil {
			return newBatchError(CodeInvalidPlan, "",
				fmt.Sprintf("item %d (ID %q) has an unsafe or empty Name", i, item.ID), err)
		}
	}
	return nil
}

// cleanRelativeName validates a caller-provided relative name and returns
// its cleaned slash-separated form. It rejects empty names, NUL bytes,
// absolute/volume-qualified names and names whose cleaned form escapes the
// root (".." at the top). In-root ".." components are cleaned away.
func cleanRelativeName(name string) (string, error) {
	if name == "" {
		return "", errors.New("empty relative name")
	}
	if strings.ContainsRune(name, 0) {
		return "", errors.New("name contains a NUL byte")
	}
	native := filepath.FromSlash(name)
	if filepath.IsAbs(native) || filepath.VolumeName(native) != "" {
		return "", errors.New("name must be relative to the batch root")
	}
	cleaned := filepath.Clean(native)
	if cleaned == ".." || strings.HasPrefix(cleaned, ".."+string(filepath.Separator)) {
		return "", errors.New("name escapes the batch root")
	}
	return filepath.ToSlash(cleaned), nil
}

// canonicalRelative derives the canonical slash-relative audit identity of
// name inside vfsRoot using the existing VFS-aware SecureJoin walker. The
// returned value is always relative and never contains the absolute root
// directory.
func canonicalRelative(vfsRoot, name string, vfs VFS) (string, error) {
	resolved, err := SecureJoinVFS(vfsRoot, name, vfs)
	if err != nil {
		return "", err
	}
	rel, err := filepath.Rel(filepath.Clean(vfsRoot), filepath.Clean(resolved))
	if err != nil {
		return "", err
	}
	relSlash := filepath.ToSlash(rel)
	if relSlash == ".." || strings.HasPrefix(relSlash, "../") ||
		filepath.IsAbs(rel) || filepath.VolumeName(rel) != "" {
		return "", errors.New("canonical name escapes the batch root")
	}
	return relSlash, nil
}

// rootOpenBatchError categorizes a root-open failure without embedding the
// (possibly absolute) root path in the safe audit fields.
func rootOpenBatchError(err error) *BatchError {
	reason := safeLeafReason(err)
	return newBatchError(CodeRootOpen, "", "cannot open batch root: "+reason, err)
}

// runBatch processes the validated plan against an acquired handle.
func runBatch(ctx context.Context, cfg *batchConfig, handle RootHandle, vfsRoot string, plan BatchPlan) (*BatchResult, error) {
	meter := cfg.meter
	if meter == nil {
		meter = &limitMeter{limit: cfg.limits.MaxBatchBytes}
	}

	result := &BatchResult{Entries: make([]BatchEntry, 0, len(plan.Items))}

	for i, item := range plan.Items {
		// Cancellation boundary before starting the next item.
		if err := ctx.Err(); err != nil {
			appendCanceledEntries(&result.Entries, i, plan, CodeCanceledBeforeStart, err)
			result.Completed = false
			result.Err = batchCancelError(err)
			return result, result.Err
		}

		if cfg.observer != nil {
			cfg.observer.ObserveItemStart(i, item)
		}
		entry := processBatchItem(ctx, cfg, handle, meter, cfg.limits, vfsRoot, i, item)
		if cfg.observer != nil {
			cfg.observer.ObserveItemDone(i, entry)
		}

		result.Entries = append(result.Entries, entry)
		result.BytesRead += entry.BytesRead

		switch {
		case entry.Status == EntryCanceled:
			// The interrupted/race-canceled entry is already recorded;
			// every later planned item is explicitly not started.
			appendCanceledEntries(&result.Entries, i+1, plan, CodeCanceledBeforeStart, context.Canceled)
			result.Completed = false
			cause := ctx.Err()
			if cause == nil {
				cause = context.Canceled
			}
			result.Err = batchCancelError(cause)
			return result, result.Err

		case entry.Code == CodeBatchByteQuota:
			appendSkippedQuotaEntries(&result.Entries, i+1, plan)
			result.Completed = false
			result.Err = newBatchError(CodeBatchByteQuota, "",
				"batch byte quota exhausted; remaining items were not started", ErrBatchByteQuota)
			return result, result.Err
		}
	}

	result.Completed = true
	return result, nil
}

// processBatchItem handles one plan item: canonical identity, root open,
// regular-file gate and metered bounded read.
func processBatchItem(ctx context.Context, cfg *batchConfig, handle RootHandle, meter ByteMeter,
	limits BatchLimits, vfsRoot string, index int, item BatchItem) BatchEntry {

	entry := rosterEntry(index, item)

	// 1) Canonical audit identity via the existing VFS/SecureJoin adapter.
	canonical, err := canonicalRelative(vfsRoot, item.Name, cfg.vfs)
	if err != nil {
		entry.Status = EntryFailed
		entry.Code = CodeCanonicalIdentity
		entry.Message = "canonical identity resolution failed"
		entry.Err = newBatchError(CodeCanonicalIdentity, entry.Path, entry.Message, err)
		return entry
	}
	entry.Canonical = canonical

	// 2) Cancellation may have arrived while the observer hook ran.
	if err := ctx.Err(); err != nil {
		return asCanceled(entry, CodeCanceledBeforeStart, err)
	}

	// 3) Open through the os.Root fence using the explicit relative name.
	file, err := handle.Open(filepath.FromSlash(entry.Path))
	if err != nil {
		code := categorizeFS(err, CodeOpenFailed)
		reason := safeLeafReason(err)
		entry.Status = EntryFailed
		entry.Code = code
		entry.Message = reason
		entry.Err = newBatchError(code, entry.Path, reason, err)
		return entry
	}
	defer func() { _ = file.Close() }()

	// 4) Authoritative regular-file check on the opened handle (fstat),
	//    which is race-free with respect to symlink swaps.
	info, err := file.Stat()
	if err != nil {
		reason := safeLeafReason(err)
		entry.Status = EntryFailed
		entry.Code = CodeStatFailed
		entry.Message = reason
		entry.Err = newBatchError(CodeStatFailed, entry.Path, reason, err)
		return entry
	}
	entry.Size = info.Size()
	if !info.Mode().IsRegular() {
		reason := fmt.Sprintf("opened object is not a regular file (mode %s)", info.Mode().String())
		entry.Status = EntryFailed
		entry.Code = CodeNotRegular
		entry.Message = reason
		entry.Err = newBatchError(CodeNotRegular, entry.Path, reason, nil)
		return entry
	}

	// 5) Metered, bounded read loop.
	hasher := sha256.New()
	var content []byte
	var fileRead int64
	buf := make([]byte, readChunkSize)

	for {
		if err := ctx.Err(); err != nil {
			entry.BytesRead = fileRead
			return asCanceled(entry, CodeCanceledDuringRead, err)
		}

		want := int64(len(buf))
		if limits.MaxFileBytes > 0 {
			// Allow MaxFileBytes+1 bytes so an over-limit file is
			// detected with a deterministic boundary.
			allowed := limits.MaxFileBytes - fileRead + 1
			if allowed < 1 {
				allowed = 1
			}
			if allowed < want {
				want = allowed
			}
		}

		n, readErr := file.Read(buf[:want])
		if n > 0 {
			fileRead += int64(n)
			entry.BytesRead = fileRead
			_, _ = hasher.Write(buf[:n])
			content = append(content, buf[:n]...)

			// Bill the bytes actually read, then enforce batch quota.
			if chargeErr := meter.Charge(int64(n)); chargeErr != nil {
				entry.Status = EntryFailed
				entry.Code = CodeBatchByteQuota
				entry.Message = "batch byte quota rejected the actual-read charge"
				entry.Err = newBatchError(CodeBatchByteQuota, entry.Path, entry.Message, chargeErr)
				return entry
			}

			if limits.MaxFileBytes > 0 && fileRead > limits.MaxFileBytes {
				reason := fmt.Sprintf("file exceeds MaxFileBytes=%d", limits.MaxFileBytes)
				entry.Status = EntryFailed
				entry.Code = CodeTooLarge
				entry.Message = reason
				entry.Err = newBatchError(CodeTooLarge, entry.Path, reason, nil)
				return entry
			}
		}

		if readErr != nil {
			if errors.Is(readErr, io.EOF) {
				break
			}
			if errors.Is(readErr, context.Canceled) || errors.Is(readErr, context.DeadlineExceeded) {
				entry.BytesRead = fileRead
				return asCanceled(entry, CodeCanceledDuringRead, readErr)
			}
			code := categorizeFS(readErr, CodeReadFailed)
			reason := safeLeafReason(readErr)
			entry.Status = EntryFailed
			entry.Code = code
			entry.Message = reason
			entry.Err = newBatchError(code, entry.Path, reason, readErr)
			return entry
		}

		// A meter double or observer hook may cancel the context during
		// accounting; observe it at the chunk boundary.
		if err := ctx.Err(); err != nil {
			entry.BytesRead = fileRead
			return asCanceled(entry, CodeCanceledDuringRead, err)
		}
	}

	entry.Content = content
	entry.SHA256 = hex.EncodeToString(hasher.Sum(nil))
	entry.Status = EntryOK
	entry.Code = CodeOK
	return entry
}

// rosterEntry builds the identity fields shared by every record for an item.
func rosterEntry(index int, item BatchItem) BatchEntry {
	path, _ := cleanRelativeName(item.Name) // plan validation already accepted it
	return BatchEntry{
		Index: index,
		ID:    item.ID,
		Name:  item.Name,
		Path:  path,
	}
}

// asCanceled marks an entry as canceled at the given stage.
func asCanceled(entry BatchEntry, code ErrorCode, cause error) BatchEntry {
	entry.Status = EntryCanceled
	entry.Code = code
	entry.Message = "batch canceled"
	entry.Err = newBatchError(code, entry.Path, entry.Message, cause)
	return entry
}

// appendCanceledEntries appends explicit not-started records for indices
// [from, len(plan)).
func appendCanceledEntries(dst *[]BatchEntry, from int, plan BatchPlan, code ErrorCode, cause error) {
	for j := from; j < len(plan.Items); j++ {
		entry := rosterEntry(j, plan.Items[j])
		entry.Status = EntryCanceled
		entry.Code = code
		entry.Message = "item not started: batch canceled"
		entry.Err = newBatchError(code, entry.Path, entry.Message, cause)
		*dst = append(*dst, entry)
	}
}

// appendSkippedQuotaEntries appends not-started records after a batch byte
// quota stop.
func appendSkippedQuotaEntries(dst *[]BatchEntry, from int, plan BatchPlan) {
	for j := from; j < len(plan.Items); j++ {
		entry := rosterEntry(j, plan.Items[j])
		entry.Status = EntrySkipped
		entry.Code = CodeBatchByteQuota
		entry.Message = "item not started: batch byte quota exhausted"
		entry.Err = newBatchError(CodeBatchByteQuota, entry.Path, entry.Message, ErrBatchByteQuota)
		*dst = append(*dst, entry)
	}
}

// batchCancelError builds the batch-level cancellation error.
func batchCancelError(cause error) *BatchError {
	message := "batch canceled"
	if cause != nil {
		message = "batch canceled: " + cause.Error()
	}
	return newBatchError(CodeCanceled, "", message, cause)
}

// categorizeFS maps a filesystem error to a stable audit code.
func categorizeFS(err error, fallback ErrorCode) ErrorCode {
	switch {
	case errors.Is(err, os.ErrNotExist), errors.Is(err, syscall.ENOENT), errors.Is(err, syscall.ENOTDIR):
		return CodeNotFound
	case errors.Is(err, os.ErrPermission), errors.Is(err, syscall.EACCES), errors.Is(err, syscall.EPERM):
		return CodePermission
	case errors.Is(err, syscall.ELOOP):
		return CodeSymlinkLoop
	default:
		return fallback
	}
}

// safeLeafReason returns the leaf cause's text. For os.PathError chains the
// leaf is a syscall.Errno with a path-free message; custom causes from
// injected doubles are only used in non-serialized unwrap chains.
func safeLeafReason(err error) string {
	leaf := leafCause(err)
	if leaf == nil {
		return ""
	}
	return leaf.Error()
}
