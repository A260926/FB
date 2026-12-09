package nutsdb

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

func (db *DB) recoverMergeManifest() error {
	manifest, err := loadMergeManifest(db.opt.Dir)
	if err != nil {
		return err
	}
	if manifest == nil {
		// A crash while writing the very first manifest leaves its temp file
		// behind without a manifest to recover from.
		if err := removeMergeManifestTemp(db.opt.Dir); err != nil {
			return err
		}
		return removeKeepHintTempFiles(db.opt.Dir)
	}

	switch manifest.Status {
	case manifestStatusWriting:
		keep := make(map[int64]struct{}, len(manifest.PendingOldFileIDs)+len(manifest.KeepFileIDs))
		for _, fid := range manifest.PendingOldFileIDs {
			if !IsMergeFile(fid) {
				continue
			}
			keep[fid] = struct{}{}
		}
		// Selective merging leaves previously produced merge files in place when
		// they are too live to be worth rewriting. They must survive the purge
		// of the interrupted merge's own outputs.
		for _, fid := range manifest.KeepFileIDs {
			keep[fid] = struct{}{}
		}
		if err := purgeMergeFilesWithHook(db.opt.Dir, keep, db.closeCachedFd); err != nil {
			return fmt.Errorf("purge stale merge files: %w", err)
		}
		// The merge never committed, so no data file was removed. The original
		// file set (and therefore the full entry history) is intact, making the
		// staged filtered hints unnecessary and unsafe to leave behind: drop
		// every keep-hint temp before the original hint state is used again.
		if err := removeKeepHintTempFiles(db.opt.Dir); err != nil {
			return err
		}
		if err := mergeSyncDir(db.opt.Dir); err != nil {
			return fmt.Errorf("sync dir after purging merge files: %w", err)
		}
		if err := removeMergeManifest(db.opt.Dir); err != nil {
			return err
		}
	case manifestStatusCommitted:
		for _, fid := range manifest.PendingOldFileIDs {
			dataPath := getDataPath(fid, db.opt.Dir)
			db.closeCachedFd(dataPath)
			if err := mergeRemoveFile(dataPath); err != nil && !errors.Is(err, os.ErrNotExist) {
				return fmt.Errorf("remove old data file %d: %w", fid, err)
			}
			if err := mergeRemoveFile(getHintPath(fid, db.opt.Dir)); err != nil && !errors.Is(err, os.ErrNotExist) {
				return fmt.Errorf("remove old hint file %d: %w", fid, err)
			}
		}
		// Finish publishing the filtered hints of the kept files. A crash can
		// leave some renames done and others still staged; each remaining temp
		// is renamed over its hint path. Kept data files stay in place, so
		// these hints are what hide their stale entries on reopen.
		if err := recoverKeepHintFiles(db.opt.Dir, manifest.KeepFileIDs); err != nil {
			return err
		}
		if err := removeMergeManifestTemp(db.opt.Dir); err != nil {
			return err
		}
		// The removals must be durable before the manifest goes away, so that a
		// power loss cannot resurrect an old file next to a merge file that
		// already replaced it.
		if err := mergeSyncDir(db.opt.Dir); err != nil {
			return fmt.Errorf("sync dir after removing old files: %w", err)
		}
		if err := removeMergeManifest(db.opt.Dir); err != nil {
			return err
		}
	default:
		return fmt.Errorf("unknown merge manifest status %q", manifest.Status)
	}

	return nil
}

// closeCachedFd closes the file descriptor cached for path, if any. Recovery
// may run while the database is live (a leftover manifest from an interrupted
// merge), so a cached descriptor must not survive the removal of its file.
// The file manager is not initialized yet in every call path, hence the nil
// checks.
func (db *DB) closeCachedFd(path string) {
	if db.fm == nil || db.fm.fdm == nil {
		return
	}
	_ = db.fm.fdm.CloseByPath(path)
}

// removeKeepHintTempFiles deletes every staged keep-hint temp file in dir.
// It is used when an interrupted merge never committed: the original data and
// hint files are still authoritative, so the staged hints must not survive.
func removeKeepHintTempFiles(dir string) error {
	entries, err := os.ReadDir(dir)
	if err != nil {
		return err
	}
	for _, entry := range entries {
		if entry.IsDir() {
			continue
		}
		name := entry.Name()
		if !strings.HasSuffix(name, keepHintTempSuffix) {
			continue
		}
		if err := mergeRemoveFile(filepath.Join(dir, name)); err != nil && !errors.Is(err, os.ErrNotExist) {
			return fmt.Errorf("remove keep-hint temp %s: %w", name, err)
		}
	}
	return nil
}

// recoverKeepHintFiles finishes publishing the filtered hints of kept files
// after a committed manifest interrupted the merge. A temp named
// "<hintPath>.keep.tmp" is renamed over its hint path; temps that no longer
// have a counterpart (the rename already happened before the crash) are simply
// absent. The kept files are limited to the ones the manifest recorded so a
// stray temp from an older run is never applied to the wrong file.
func recoverKeepHintFiles(dir string, keepIDs []int64) error {
	for _, fid := range keepIDs {
		tmpPath := getHintPath(fid, dir) + keepHintTempSuffix
		if _, err := os.Stat(tmpPath); err != nil {
			if errors.Is(err, os.ErrNotExist) {
				continue
			}
			return err
		}
		hintPath := getHintPath(fid, dir)
		if err := mergeRenameFile(tmpPath, hintPath); err != nil {
			return fmt.Errorf("recover keep-hint for file %d: %w", fid, err)
		}
	}
	return nil
}
