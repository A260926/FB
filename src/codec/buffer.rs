//! Bounded, self-compacting receive buffer for the ZMTP framed reader.
//!
//! The buffer owns a single [`BytesMut`] and enforces two invariants:
//!
//! * it never grows by more than one configured maximum read chunk per read,
//!   so a frame header can never trigger an allocation sized after an
//!   untrusted length field;
//! * bytes handed out as [`Bytes`] either live in a tight allocation of their
//!   own or take over the whole backing allocation. A retained message can
//!   therefore never strand a large arena of unrelated bytes.
//!
//! Small frames are copied into a tightly sized allocation so the backing
//! buffer stays reusable and is released once the connection goes idle.
//! Frames at least as large as the maximum read chunk are detached
//! zero-copy, together with the backing allocation.

use bytes::{Buf, Bytes, BytesMut};

pub(super) struct ReadBuffer {
    storage: BytesMut,
    // Consumed bytes still occupying the front of `storage`.
    head: usize,
    initial_capacity: usize,
    max_chunk_size: usize,
}

impl ReadBuffer {
    pub(super) fn new(initial_capacity: usize, max_chunk_size: usize) -> Self {
        // Start without an allocation; the first read sizes the storage exactly.
        Self {
            storage: BytesMut::with_capacity(0),
            head: 0,
            initial_capacity,
            max_chunk_size,
        }
    }

    /// Number of unconsumed bytes currently buffered.
    pub(super) fn len(&self) -> usize {
        self.storage.len() - self.head
    }

    pub(super) fn is_empty(&self) -> bool {
        self.len() == 0
    }

    pub(super) fn as_bytes(&self) -> &[u8] {
        &self.storage[self.head..]
    }

    /// Capacity of the backing allocation, including consumed prefix bytes.
    #[cfg(test)]
    pub(super) fn capacity(&self) -> usize {
        self.storage.capacity()
    }

    pub(super) fn read_u8(&mut self) -> u8 {
        let value = self.storage[self.head];
        self.head += 1;
        self.release_if_empty();
        value
    }

    pub(super) fn read_u64_be(&mut self) -> u64 {
        let mut raw = [0u8; 8];
        raw.copy_from_slice(&self.storage[self.head..self.head + 8]);
        self.head += 8;
        let value = u64::from_be_bytes(raw);
        self.release_if_empty();
        value
    }

    /// Detaches `n` unconsumed bytes as an independently owned [`Bytes`].
    pub(super) fn take(&mut self, n: usize) -> Bytes {
        debug_assert!(n <= self.len());
        if n == 0 {
            return Bytes::new();
        }

        if self.storage.is_unique() && n >= self.max_chunk_size {
            // Large frame: hand over the backing allocation itself. Freezing a
            // unique buffer is O(1) and the subsequent split never copies the
            // frame bytes.
            self.storage.advance(self.head);
            self.head = 0;
            let mut frozen =
                std::mem::replace(&mut self.storage, BytesMut::with_capacity(0)).freeze();
            if n == frozen.len() {
                return frozen;
            }
            let frame = frozen.split_to(n);
            // Only a prefetched tail of at most one read chunk remains. Copy it
            // back into active storage (From<&[u8]> is stable across bytes 1.x).
            self.storage = BytesMut::from(&frozen[..]);
            return frame;
        }

        // Small frame (or a shared backing): a tight copy keeps the retained
        // footprint proportional to the frame and leaves the backing storage
        // available for the next reads.
        let frame = Bytes::copy_from_slice(&self.storage[self.head..self.head + n]);
        self.head += n;
        self.release_if_empty();
        frame
    }

    /// Ensures an initialized slice of `slice_len` bytes is available starting
    /// `start` unconsumed bytes into the buffer. Growth per call is bounded by
    /// one maximum read chunk because the reader never asks for more.
    pub(super) fn prepare_read(&mut self, start: usize, slice_len: usize) {
        debug_assert!(start <= self.len());
        if slice_len == 0 {
            return;
        }

        let needed_end = self.head + start + slice_len;
        if needed_end <= self.storage.capacity() {
            if needed_end > self.storage.len() {
                self.storage.resize(needed_end, 0);
            }
            return;
        }

        // The requested range does not fit. Reclaim any consumed prefix before
        // deciding whether the backing allocation must grow.
        self.compact();
        let end = start + slice_len;
        if end <= self.storage.capacity() {
            if end > self.storage.len() {
                self.storage.resize(end, 0);
            }
            return;
        }

        let capacity = self.storage.capacity();
        let target = self.storage.len().max(end);
        // The desired capacity is computed here explicitly: double while below
        // the maximum chunk for cheap burst growth, then grow by the exact
        // remaining range so a retained large frame carries no speculative
        // headroom. `reserve_exact` honors it; the amortizing `reserve` would
        // round a multi-MiB frame up toward twice its size.
        let new_capacity = if capacity == 0 {
            target.max(self.initial_capacity)
        } else if capacity < self.max_chunk_size && target <= self.max_chunk_size {
            (capacity * 2).max(target).min(self.max_chunk_size)
        } else {
            target
        };
        self.storage
            .reserve_exact(new_capacity.saturating_sub(self.storage.len()));
        if end > self.storage.len() {
            self.storage.resize(end, 0);
        }
    }

    pub(super) fn read_slice(&mut self, start: usize, slice_len: usize) -> &mut [u8] {
        let begin = self.head + start;
        &mut self.storage[begin..begin + slice_len]
    }

    /// Fixes the buffered length after a read reported `n` bytes.
    pub(super) fn commit_read(&mut self, start: usize, n: usize) {
        self.storage.truncate(self.head + start + n);
    }

    /// Reverts the initialized tail prepared for a read that reported an error.
    pub(super) fn rollback_read(&mut self, start: usize) {
        self.storage.truncate(self.head + start);
    }

    /// Releases the backing allocation once every buffered byte was consumed.
    pub(super) fn release_if_empty(&mut self) {
        if self.head > 0 && self.storage.len() == self.head && self.storage.is_unique() {
            self.storage = BytesMut::with_capacity(0);
            self.head = 0;
        }
    }

    /// Moves unconsumed bytes to the front of a uniquely owned allocation.
    fn compact(&mut self) {
        if self.head == 0 || !self.storage.is_unique() {
            return;
        }
        let remaining = self.storage.len() - self.head;
        self.storage.copy_within(self.head.., 0);
        self.storage.truncate(remaining);
        self.head = 0;
    }

    #[cfg(test)]
    pub(super) fn extend_from_slice(&mut self, data: &[u8]) {
        self.compact();
        debug_assert_eq!(self.head, 0);
        self.storage.extend_from_slice(data);
    }
}
