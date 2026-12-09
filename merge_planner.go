package nutsdb

import (
	"errors"
	"io"
	"sort"

	"github.com/nutsdb/nutsdb/internal/core"
)

// mergeTriggerGarbageFraction is the aggregate stale fraction all data files
// must reach before a merge runs at all. Below it, Merge() is a no-op and the
// caller keeps appending to the active file. Spacing merges out this way
// amortizes the rewrite of still-live entries over more user writes. It stays
// below the space-overhead budget, leaving headroom for preallocated slack.
const mergeTriggerGarbageFraction = 0.11

// mergeReclaimTargetFraction is the low-water mark a merge compacts back down
// to. A merge stops rewriting files as soon as the remaining aggregate stale
// fraction is at or below it, so each merge moves the fewest live bytes needed
// to stay comfortably under the space budget rather than compacting every file
// that carries any garbage. The stale bytes left in kept files still occupy
// disk, so the value must stay below the allowed space-overhead fraction with
// margin; they are hidden from reopen by filtered hint files.
const mergeReclaimTargetFraction = 0.09

// mergePlanKind classifies a pending file for one merge run.
type mergePlanKind int

const (
	// mergeSkip leaves the data file untouched. Every entry it stores is still
	// reachable, or its stale portion is hidden from reopen by a filtered hint
	// file.
	mergeSkip mergePlanKind = iota
	// mergeSelective rewrites only the entries still reachable from the
	// indexes; the original file is deleted once the merge commits.
	mergeSelective
)

// mergeFilePlan describes how a single pending data file participates.
type mergeFilePlan struct {
	fid       int64
	kind      mergePlanKind
	totalSize int64 // bytes occupied by parsed entries in the file
	liveSize  int64 // bytes occupied by entries still reachable at the cut point
	staleSize int64 // bytes occupied by overwritten, deleted or expired entries
	// liveHints holds a hint for every reachable entry of a kept file that
	// still contains stale entries. The hints replace the file's hint file so
	// recovery never re-indexes the stale bytes. It is empty for files that
	// are rewritten or already fully live.
	liveHints []*HintEntry
}

// planFiles scans every pending file without writing anything and decides
// which files must be rewritten. The liveness decision is the same one
// rewriteFile applies later, so a file is never selected on entries the
// rewrite would drop. The collection cut-point snapshot must already be
// captured; BTree entries are checked against the live index under db.mu.
func (job *mergeV2Job) planFiles() ([]mergeFilePlan, error) {
	plans := make([]mergeFilePlan, 0, len(job.pending))
	for _, fid := range job.pending {
		plan, err := job.planFile(fid)
		if err != nil {
			return nil, err
		}
		plans = append(plans, plan)
	}
	job.selectFilesToRewrite(plans)
	return plans, nil
}

// selectFilesToRewrite chooses the smallest set of files whose compaction
// brings the aggregate stale fraction back down to mergeReclaimTargetFraction.
// Candidates are considered from most to least stale, which minimizes the live
// bytes moved per stale byte reclaimed: a file that is mostly garbage gives up
// a lot of space while moving few live entries. Files that are not rewritten
// keep their data in place; when hint files are enabled their stale entries are
// hidden by a filtered hint, otherwise every file carrying stale bytes has to
// be rewritten because nothing else can hide those bytes on reopen.
func (job *mergeV2Job) selectFilesToRewrite(plans []mergeFilePlan) {
	var totalLive, totalStale int64
	for _, p := range plans {
		totalLive += p.liveSize
		totalStale += p.staleSize
	}

	candidates := make([]int, 0, len(plans))
	for i, p := range plans {
		if p.staleSize > 0 {
			candidates = append(candidates, i)
		}
	}
	sort.Slice(candidates, func(a, b int) bool {
		fa, fb := plans[candidates[a]], plans[candidates[b]]
		sa := float64(fa.staleSize) / float64(fa.totalSize)
		sb := float64(fb.staleSize) / float64(fb.totalSize)
		if sa != sb {
			return sa > sb
		}
		return fa.fid < fb.fid
	})

	// Without hint files, stale bytes in a kept data file cannot be hidden on
	// reopen, so every file that carries any must be rewritten.
	if !job.db.opt.EnableHintFile {
		for _, i := range candidates {
			plans[i].kind = mergeSelective
			plans[i].liveHints = nil
		}
		return
	}

	remainingStale := totalStale
	// After rewriting a file, its live bytes re-enter as fresh, zero-stale
	// output, so the post-merge footprint is all live bytes plus the stale
	// bytes left in the files we keep.
	for _, i := range candidates {
		// A file with no live entry cannot be kept safely: an empty hint would
		// hide it, but rewriting it writes nothing and simply removes the dead
		// file, which is strictly cheaper and never depends on the thresholds
		// below. Force the rewrite regardless of the remaining budget.
		mustRewrite := plans[i].liveSize == 0
		if !mustRewrite && remainingStale <= 0 {
			break
		}
		if !mustRewrite {
			denom := totalLive + remainingStale
			if denom > 0 && float64(remainingStale)/float64(denom) <= mergeReclaimTargetFraction {
				break
			}
		}
		plans[i].kind = mergeSelective
		plans[i].liveHints = nil
		remainingStale -= plans[i].staleSize
	}
}

// planFile scans one file and accounts for the exact size of every parsed
// entry and of the subset that is live at the cut point. Files that stay in
// place but carry stale entries get a filtered set of hints so the stale
// entries cannot come back on reopen.
func (job *mergeV2Job) planFile(fid int64) (mergeFilePlan, error) {
	plan := mergeFilePlan{fid: fid, kind: mergeSkip}

	path := getDataPath(fid, job.db.opt.Dir)
	fr, err := newFileRecovery(path, job.db.opt.BufferSizeOfRecovery)
	if err != nil {
		return plan, err
	}
	defer func() { _ = fr.release() }()

	off := int64(0)
	for off < fr.size {
		if err := job.checkCancelled(); err != nil {
			return plan, err
		}

		entry, err := fr.readEntry(off)
		if err != nil {
			if errors.Is(err, io.EOF) || errors.Is(err, ErrIndexOutOfBound) ||
				errors.Is(err, io.ErrUnexpectedEOF) || errors.Is(err, core.ErrHeaderSizeOutOfBounds) {
				break
			}
			return plan, err
		}
		if entry == nil {
			break
		}
		size := entry.Size()
		if size <= 0 {
			off++
			continue
		}
		entryOff := off
		off += size
		plan.totalSize += size

		if entry.IsFilter() {
			plan.staleSize += size
			continue
		}
		if job.db.ttlService.IsExpired(entry.Meta.TTL, entry.Meta.Timestamp) {
			plan.staleSize += size
			continue
		}

		if !job.entryLiveAtCutPoint(entry, fid, uint64(entryOff)) {
			plan.staleSize += size
			continue
		}
		plan.liveSize += size
		// A data file kept in place must be reopen-safe. Record a hint for
		// each live entry; if the file stays selected as kept, these hints
		// replace its hint file before the merge commits.
		if job.db.opt.EnableHintFile {
			hint := newHintEntryFromEntry(entry, fid, uint64(entryOff))
			hint.Status = Committed
			plan.liveHints = append(plan.liveHints, hint)
		}
	}

	if plan.staleSize == 0 {
		// Fully live: the existing hint file (if any) already matches, and a
		// raw data scan would only see live entries, so no hint work is needed.
		plan.liveHints = nil
	}
	return plan, nil
}

// entryLiveAtCutPoint reports whether an entry is reachable at the merge cut
// point. Collection entries use the immutable cut-point snapshot because their
// operations are not idempotent; BTree entries are idempotent and are checked
// against the live index under the read lock. rewriteFile and the planner must
// use the same predicate so their decisions cannot diverge.
func (job *mergeV2Job) entryLiveAtCutPoint(entry *core.Entry, fid int64, off uint64) bool {
	if job.hasCollectionSnapshot && !entry.IsBelongsToBTree() {
		return job.isLiveAtCutPoint(entry, fid, off)
	}
	job.db.mu.RLock()
	live := job.db.isPendingMergeEntry(entry, fid, off)
	job.db.mu.RUnlock()
	return live
}
