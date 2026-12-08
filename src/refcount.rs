use std::{
    cmp::Reverse,
    collections::{BinaryHeap, HashMap},
    sync::{Arc, Mutex},
};

/// Tracks the timestamps of the reads that are still alive.
///
/// Every read-only transaction registers the read timestamp it was opened at
/// and keeps the returned [`DiscardRef`] for its whole lifetime. The smallest
/// registered timestamp is the oldest committed state that must still be
/// readable, and therefore the timestamp at or below which compaction is
/// allowed to discard stale versions and deletion markers.
///
/// Unlike a channel based watermark, every operation here runs synchronously
/// under a mutex, so dropping the last reader immediately advances the safe
/// timestamp. This keeps version garbage collection tight even when
/// transactions are created and discarded at a very high rate.
struct RefCountInner {
    /// Heap of timestamps that currently have at least one live reader
    /// (entries whose reader count has dropped to zero are popped on release).
    pending: BinaryHeap<Reverse<u64>>,
    /// Number of live readers for each timestamp.
    counts: HashMap<u64, u64>,
    /// High watermark of timestamps whose readers have all finished. Only
    /// meaningful while there is no live reader.
    safe_ts: u64,
}

#[derive(Clone)]
pub(crate) struct RefCount {
    inner: Arc<Mutex<RefCountInner>>,
}

impl RefCount {
    pub(crate) fn new() -> Self {
        Self {
            inner: Arc::new(Mutex::new(RefCountInner {
                pending: BinaryHeap::new(),
                counts: HashMap::new(),
                safe_ts: 0,
            })),
        }
    }

    /// Registers a read at `ts`. The returned guard must be kept alive until
    /// the read (snapshot / transaction) is finished.
    pub(crate) fn register(&self, ts: u64) -> DiscardRef {
        let mut inner = self.inner.lock().unwrap();
        let count = inner.counts.entry(ts).or_insert(0);
        let is_new = *count == 0;
        *count += 1;
        if is_new {
            inner.pending.push(Reverse(ts));
        }
        DiscardRef {
            inner: self.inner.clone(),
            ts,
        }
    }

    /// The largest timestamp at or below which no live reader exists, i.e. the
    /// oldest version that compaction may safely garbage collect.
    ///
    /// While at least one read is alive this is one less than the oldest live
    /// reader's timestamp (read timestamps can be reused when no commit happens
    /// between two reads, so the reader's own timestamp must never be treated
    /// as collectable). With no live reader it falls back to the high watermark
    /// of every timestamp that has already finished.
    pub(crate) fn safe_ts(&self) -> u64 {
        let inner = self.inner.lock().unwrap();
        match inner.pending.peek() {
            Some(&Reverse(ts)) => ts.saturating_sub(1),
            None => inner.safe_ts,
        }
    }

    /// Fast-forwards the safe timestamp without any registered readers. Used
    /// when opening an existing database whose whole history already has no
    /// active reader.
    pub(crate) fn init_safe_ts(&self, val: u64) {
        let mut inner = self.inner.lock().unwrap();
        debug_assert!(inner.pending.is_empty());
        if val > inner.safe_ts {
            inner.safe_ts = val;
        }
    }

    /// The read timestamp of the oldest currently alive reader, if any.
    /// The heap front is always a live entry (zero-count entries are popped
    /// from the front whenever a reader is released), so this is accurate.
    pub(crate) fn min_reader_ts(&self) -> Option<u64> {
        self.inner
            .lock()
            .unwrap()
            .pending
            .peek()
            .map(|&Reverse(ts)| ts)
    }
}

/// A live read registered in a [`RefCount`]. Dropping it releases the read and
/// immediately advances the safe timestamp if it was the oldest one.
pub(crate) struct DiscardRef {
    inner: Arc<Mutex<RefCountInner>>,
    ts: u64,
}

impl Drop for DiscardRef {
    fn drop(&mut self) {
        let mut inner = self.inner.lock().unwrap();

        if let Some(count) = inner.counts.get_mut(&self.ts) {
            *count -= 1;
            if *count == 0 {
                inner.counts.remove(&self.ts);
            }
        }

        // Advance the safe timestamp through every reader that has now finished.
        while let Some(&Reverse(ts)) = inner.pending.peek() {
            if inner.counts.contains_key(&ts) {
                break;
            }
            inner.pending.pop();
            if ts > inner.safe_ts {
                inner.safe_ts = ts;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_safe_ts_tracks_oldest_reader() {
        let rc = RefCount::new();
        assert_eq!(rc.safe_ts(), 0);

        let r5 = rc.register(5);
        let r3 = rc.register(3);
        let _r7 = rc.register(7);
        // Oldest live reader is at 3, so only versions below it are collectable.
        assert_eq!(rc.safe_ts(), 2);

        // Dropping a newer reader must not move the safe timestamp.
        drop(r5);
        assert_eq!(rc.safe_ts(), 2);

        // Dropping the oldest reader advances it to the next live reader minus one.
        drop(r3);
        assert_eq!(rc.safe_ts(), 6);
    }

    #[test]
    fn test_multiple_readers_same_ts() {
        let rc = RefCount::new();

        let a = rc.register(4);
        let b = rc.register(4);
        // A reader at 4 still needs its own timestamp, so it is not collectable.
        assert_eq!(rc.safe_ts(), 3);
        drop(a);
        // One reader at 4 is still alive.
        assert_eq!(rc.safe_ts(), 3);
        drop(b);
        // No reader left: the finished timestamp itself becomes collectable.
        assert_eq!(rc.safe_ts(), 4);
    }

    #[test]
    fn test_reads_finishing_out_of_order() {
        let rc = RefCount::new();

        let r2 = rc.register(2);
        let r9 = rc.register(9);
        assert_eq!(rc.safe_ts(), 1);
        drop(r9);
        assert_eq!(rc.safe_ts(), 1);
        drop(r2);
        // Both finished: the safe timestamp catches up to the largest of them.
        assert_eq!(rc.safe_ts(), 9);
    }

    #[test]
    fn test_init_safe_ts() {
        let rc = RefCount::new();
        rc.init_safe_ts(100);
        assert_eq!(rc.safe_ts(), 100);

        let r = rc.register(105);
        assert_eq!(rc.safe_ts(), 104);
        drop(r);
        assert_eq!(rc.safe_ts(), 105);
    }
}
