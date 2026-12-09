// Copyright (c) 2011 Jan Kokemüller
// Copyright (c) 2020 Sebastian Dröge <sebastian@centricular.com>
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

use crate::{energy_to_loudness, Error};

use std::cell::RefCell;
use std::collections::VecDeque;
use std::fmt;

// TODO: Create this at compile-time once f64::powf is a const function
use crate::histogram_bins::BOUNDARIES as HISTOGRAM_BOUNDARIES;
use crate::histogram_bins::ENERGIES as HISTOGRAM_ENERGIES;

fn find_histogram_index(energy: f64) -> usize {
    let mut min = 0;
    let mut max = 1000;

    // Binary search
    loop {
        let mid = (min + max) / 2;
        if energy >= HISTOGRAM_BOUNDARIES[mid] {
            min = mid;
        } else {
            max = mid;
        }

        if max - min == 1 {
            break;
        }
    }

    min
}

/// Histogram of measured energies. See HISTOGRAM_BOUNDARIES and HISTOGRAM_ENERGIES for
/// the bins of the histogram.
pub struct Histogram(Box<[u64; 1000]>);

impl Histogram {
    fn new() -> Self {
        Histogram(Box::new([0; 1000]))
    }

    fn add(&mut self, energy: f64) {
        let idx = find_histogram_index(energy);
        self.0[idx] += 1;
    }

    fn reset(&mut self) {
        self.0.fill(0);
    }

    fn calc_relative_threshold(&self) -> (u64, f64) {
        let mut above_thresh_counter = 0;
        let mut relative_threshold = 0.0;

        for (count, energy) in Iterator::zip(self.0.iter(), HISTOGRAM_ENERGIES.iter()) {
            relative_threshold += *count as f64 * *energy;
            above_thresh_counter += *count;
        }

        (above_thresh_counter, relative_threshold)
    }

    fn loudness_range(h: &[u64; 1000]) -> f64 {
        let mut h_sum = [0; 1000];
        let mut size = 0;
        let mut power = 0.0;

        for ((count, count_sum), energy) in Iterator::zip(
            Iterator::zip(h.iter(), h_sum.iter_mut()),
            HISTOGRAM_ENERGIES.iter(),
        ) {
            size += *count;
            *count_sum = size;
            power += *count as f64 * *energy;
        }

        if size == 0 {
            return 0.0;
        }

        if power.is_nan() {
            return f64::NAN;
        }

        power /= size as f64;
        let minus_twenty_decibels = f64::powf(10.0, -20.0 / 10.0);
        let integrated = minus_twenty_decibels * power;

        let index = if integrated < HISTOGRAM_BOUNDARIES[0] {
            0
        } else {
            let index = find_histogram_index(integrated);
            if integrated > HISTOGRAM_ENERGIES[index] {
                index + 1
            } else {
                index
            }
        };
        let before = if let Some(prev_index) = index.checked_sub(1) {
            h_sum.get(prev_index).cloned().unwrap_or(0)
        } else {
            0
        };
        let size = size - before;
        if size == 0 {
            return 0.0;
        }

        let percentile_low = ((size - 1) as f64 * 0.1 + 0.5) as u64 + before;
        let percentile_high = ((size - 1) as f64 * 0.95 + 0.5) as u64 + before;

        let j = h_sum[index..]
            .binary_search(&(percentile_low + 1))
            .unwrap_or_else(std::convert::identity);
        let j = match h_sum[..index + j]
            .iter()
            .rposition(|&v| v <= percentile_low)
        {
            Some(j) => j + 1,
            None => 0,
        };
        let l_en = HISTOGRAM_ENERGIES[j];

        let j = h_sum[index..]
            .binary_search(&(percentile_high + 1))
            .unwrap_or_else(std::convert::identity);
        let j = match h_sum[..index + j]
            .iter()
            .rposition(|&v| v <= percentile_high)
        {
            Some(j) => j + 1,
            None => 0,
        };
        let h_en = HISTOGRAM_ENERGIES[j];

        energy_to_loudness(h_en) - energy_to_loudness(l_en)
    }
}

/// Sorted copy of a [`Queue`]'s energies, cached so that repeated
/// `loudness_range` queries (the logger refreshes every 100ms while a new
/// short-term block only arrives every second) do not re-sort the whole
/// history on every line.
#[derive(Debug)]
struct LraSortedCache {
    version: u64,
    sorted: Vec<f64>,
    has_nan: bool,
}

/// Append-only index over a [`Queue`]'s energies that answers the two-stage
/// gating query (`count/sum of energies >= threshold`) in roughly
/// `O(sqrt(n) * log B)` instead of scanning the whole history on every
/// refresh. Each arrival-order bucket keeps its raw values and, once full, a
/// sorted copy with prefix sums for exact suffix aggregation.
#[derive(Debug, Default)]
struct EnergyIndex {
    bucket_size: usize,
    /// Raw energies per bucket, in arrival order. The last bucket may still
    /// be open (fewer than `bucket_size` entries).
    raw: Vec<Vec<f64>>,
    /// Sorted copy of each finalized bucket.
    sorted: Vec<Vec<f64>>,
    /// Prefix sums of `sorted` (`prefix[i]` = sum of `sorted[..i]`).
    prefix: Vec<Vec<f64>>,
    /// Sum of all indexed energies (kept in arrival order).
    total_sum: f64,
    /// Whether any indexed energy is NaN (tracked incrementally).
    has_nan: bool,
}

impl EnergyIndex {
    const BUCKET_SIZE: usize = 256;

    fn new() -> Self {
        EnergyIndex {
            bucket_size: Self::BUCKET_SIZE,
            raw: Vec::new(),
            sorted: Vec::new(),
            prefix: Vec::new(),
            total_sum: 0.0,
            has_nan: false,
        }
    }

    fn clear(&mut self) {
        self.raw.clear();
        self.sorted.clear();
        self.prefix.clear();
        self.total_sum = 0.0;
        self.has_nan = false;
    }

    fn rebuild(&mut self, queue: &VecDeque<f64>) {
        self.clear();
        for energy in queue.iter() {
            self.push(*energy);
        }
    }

    fn push(&mut self, energy: f64) {
        if energy.is_nan() {
            self.has_nan = true;
        }
        self.total_sum += energy;

        if self.raw.is_empty() || self.raw.last().unwrap().len() >= self.bucket_size {
            self.raw.push(Vec::with_capacity(self.bucket_size));
            self.sorted.push(Vec::new());
            self.prefix.push(Vec::new());
        }
        let last = self.raw.len() - 1;
        self.raw[last].push(energy);

        if self.raw[last].len() == self.bucket_size {
            let mut sorted = self.raw[last].clone();
            sorted.sort_unstable_by(|a, b| a.partial_cmp(b).unwrap_or(std::cmp::Ordering::Equal));
            let mut prefix = Vec::with_capacity(sorted.len() + 1);
            prefix.push(0.0);
            let mut acc = 0.0;
            for v in &sorted {
                acc += *v;
                prefix.push(acc);
            }
            self.sorted[last] = sorted;
            self.prefix[last] = prefix;
        }
    }

    /// Count and sum of energies greater than or equal to `threshold`.
    fn count_sum_ge(&self, threshold: f64) -> (u64, f64) {
        let mut count = 0u64;
        let mut sum = 0.0;

        for (b, raw_bucket) in self.raw.iter().enumerate() {
            let finalized = self.sorted.get(b).map_or(false, |s| s.len() == raw_bucket.len());
            if finalized {
                let sorted = &self.sorted[b];
                let prefix = &self.prefix[b];
                let p = sorted.partition_point(|&v| v < threshold);
                count += (sorted.len() - p) as u64;
                sum += prefix[sorted.len()] - prefix[p];
            } else {
                for &v in raw_bucket {
                    if v >= threshold {
                        count += 1;
                        sum += v;
                    }
                }
            }
        }

        (count, sum)
    }
}

/// History of measured energies with a configurable maximum size.
pub struct Queue {
    queue: VecDeque<f64>,
    max: usize,
    /// Bumped on every insertion/reset/size change so the sorted cache can
    /// tell whether it is still current.
    version: u64,
    lra_sorted: RefCell<Option<LraSortedCache>>,
    /// Accelerates the per-refresh two-stage gated loudness query.
    index: EnergyIndex,
}

impl Queue {
    fn new(max: usize) -> Self {
        Queue {
            queue: VecDeque::with_capacity(std::cmp::min(max, 5000)),
            max,
            version: 0,
            lra_sorted: RefCell::new(None),
            index: EnergyIndex::new(),
        }
    }

    fn add(&mut self, energy: f64) {
        // Remove last element to keep the size
        if self.max == self.queue.len() {
            self.queue.pop_front();
            // The append-only index cannot represent the dropped front block;
            // rebuild it from the remaining queue.
            self.queue.push_back(energy);
            self.index.rebuild(&self.queue);
        } else {
            self.queue.push_back(energy);
            self.index.push(energy);
        }
        self.version = self.version.wrapping_add(1);
    }

    fn set_max_size(&mut self, max: usize) {
        if self.queue.len() < max {
            // FIXME: Use shrink() once stabilized
            self.queue.resize(max, 0.0);
            self.queue.shrink_to_fit();
        }
        self.max = max;
        self.index.rebuild(&self.queue);
        self.version = self.version.wrapping_add(1);
    }

    fn reset(&mut self) {
        self.queue.clear();
        self.index.clear();
        self.version = self.version.wrapping_add(1);
    }

    /// Exact BS.1770 two-stage gated loudness for this queue, using the
    /// block index instead of scanning the whole history on every call.
    fn gated_loudness_fast(&self) -> f64 {
        let n = self.queue.len();
        if n == 0 {
            return f64::NEG_INFINITY;
        }

        // Preserve the generic path's NaN propagation for pathological input.
        if self.index.has_nan {
            return f64::NAN;
        }

        // Stage-1 relative gate: -10 LU below the mean of all stored blocks
        // (the absolute -70 LU gate was applied when blocks were inserted).
        let threshold = (self.index.total_sum / n as f64) * f64::powf(10.0, -10.0 / 10.0);
        let (count, gated_sum) = self.index.count_sum_ge(threshold);
        if count == 0 {
            return f64::NEG_INFINITY;
        }
        energy_to_loudness(gated_sum / count as f64)
    }

    /// Exact EBU 3342 LRA for this queue, using a cached sorted copy.
    fn loudness_range_cached(&self) -> f64 {
        let mut cache = self.lra_sorted.borrow_mut();
        let up_to_date = cache
            .as_ref()
            .map(|c| c.version == self.version && c.sorted.len() == self.queue.len())
            .unwrap_or(false);

        if !up_to_date {
            let mut sorted = Vec::with_capacity(self.queue.len());
            let (front, back) = self.queue.as_slices();
            sorted.extend_from_slice(front);
            sorted.extend_from_slice(back);

            let mut has_nan = false;
            sorted.sort_unstable_by(|a, b| {
                if let Some(ord) = a.partial_cmp(b) {
                    ord
                } else {
                    has_nan = true;
                    a.is_nan().cmp(&b.is_nan())
                }
            });

            *cache = Some(LraSortedCache {
                version: self.version,
                sorted,
                has_nan,
            });
        }

        let cached = cache.as_ref().expect("cache was just populated");
        if cached.has_nan {
            return f64::NAN;
        }

        Queue::loudness_range(&cached.sorted)
    }

    fn calc_relative_threshold(&self) -> (u64, f64) {
        (self.queue.len() as u64, self.queue.iter().sum::<f64>())
    }

    fn loudness_range(q: &[f64]) -> f64 {
        if q.is_empty() {
            return 0.0;
        }

        let power = q.iter().sum::<f64>() / q.len() as f64;
        let minus_twenty_decibels = f64::powf(10.0, -20.0 / 10.0);
        let integrated = minus_twenty_decibels * power;

        let relgated = q.iter().take_while(|&v| *v < integrated).count();
        let relgated_size = q.len() - relgated;

        if let Some(relgated_size) = relgated_size.checked_sub(1) {
            let relgated_size = relgated_size as f64;
            let h_en = q[relgated + (relgated_size * 0.95 + 0.5) as usize];
            let l_en = q[relgated + (relgated_size * 0.1 + 0.5) as usize];

            energy_to_loudness(h_en) - energy_to_loudness(l_en)
        } else {
            0.0
        }
    }
}

#[derive(Debug)]
pub enum HistoryError {
    NoBlocksAboveThreshold,
    RelativeThresholdIsNan,
}

impl std::error::Error for HistoryError {}

impl fmt::Display for HistoryError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let message = match &self {
            Self::NoBlocksAboveThreshold => "no blocks above threshold",
            Self::RelativeThresholdIsNan => "relative threshold is NaN",
        };
        write!(f, "{message}")
    }
}

/// History of measured energies, either as histogram or a vector.
pub enum History {
    Queue(Queue),
    Histogram(Histogram),
}

impl fmt::Debug for History {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            History::Histogram(..) => f.debug_struct("History::Histogram").finish(),
            History::Queue(..) => f.debug_struct("History::Queue").finish(),
        }
    }
}

impl History {
    pub fn new(use_histogram: bool, max: usize) -> Self {
        if use_histogram {
            History::Histogram(Histogram::new())
        } else {
            History::Queue(Queue::new(max))
        }
    }

    pub fn add(&mut self, energy: f64) {
        if energy < HISTOGRAM_BOUNDARIES[0] {
            return;
        }

        match self {
            History::Histogram(ref mut h) => h.add(energy),
            History::Queue(ref mut q) => q.add(energy),
        }
    }

    pub fn set_max_size(&mut self, max: usize) {
        match self {
            History::Histogram(_) => (),
            History::Queue(ref mut q) => q.set_max_size(max),
        }
    }

    pub fn reset(&mut self) {
        match self {
            History::Histogram(ref mut h) => h.reset(),
            History::Queue(ref mut q) => q.reset(),
        }
    }

    fn calc_relative_threshold(&self) -> (u64, f64) {
        match self {
            History::Histogram(ref h) => h.calc_relative_threshold(),
            History::Queue(ref q) => q.calc_relative_threshold(),
        }
    }

    pub fn gated_loudness(&self) -> f64 {
        match self {
            // Single-queue logging uses the block index so that every 100ms
            // refresh does not re-scan the whole growing history.
            History::Queue(q) => q.gated_loudness_fast(),
            History::Histogram(_) => Self::gated_loudness_multiple(&[self]),
        }
    }

    /// Returns an Iterator over (gating_block_count, loudness) tuples.
    pub fn iter_gating_block_count_and_energy<'a>(
        s: &'a [&'a Self],
    ) -> Result<impl Iterator<Item = (u64, f64)> + 'a, HistoryError> {
        let (above_thresh_counter, relative_threshold) = s.iter().fold((0, 0.0), |mut acc, h| {
            let (above_thresh_counter, relative_threshold) = h.calc_relative_threshold();
            acc.0 += above_thresh_counter;
            acc.1 += relative_threshold;

            acc
        });

        if above_thresh_counter == 0 {
            return Err(HistoryError::NoBlocksAboveThreshold);
        }

        if relative_threshold.is_nan() {
            return Err(HistoryError::RelativeThresholdIsNan);
        }

        let relative_gate = -10.0;
        let relative_gate_factor = f64::powf(10.0, relative_gate / 10.0);
        let relative_threshold =
            (relative_threshold / above_thresh_counter as f64) * relative_gate_factor;

        let start_index = if relative_threshold < HISTOGRAM_BOUNDARIES[0] {
            0
        } else {
            let start_index = find_histogram_index(relative_threshold);
            if relative_threshold > HISTOGRAM_ENERGIES[start_index] {
                start_index + 1
            } else {
                start_index
            }
        };

        Ok(s.iter().flat_map(move |h| {
            let mut histogram_iterator = None;
            let mut queue_iterator = None;
            match h {
                History::Histogram(ref h) => {
                    histogram_iterator = Some(
                        Iterator::zip(
                            h.0[start_index..].iter(),
                            HISTOGRAM_ENERGIES[start_index..].iter(),
                        )
                        .map(|(count, energy)| {
                            let loudness = *count as f64 * *energy;
                            (*count, loudness)
                        }),
                    )
                }
                History::Queue(ref q) => {
                    queue_iterator = Some(q.queue.iter().filter_map(move |loudness| {
                        if *loudness >= relative_threshold {
                            Some((1, *loudness))
                        } else {
                            None
                        }
                    }))
                }
            }
            histogram_iterator
                .into_iter()
                .flatten()
                .chain(queue_iterator.into_iter().flatten())
        }))
    }

    pub fn gated_loudness_multiple(s: &[&Self]) -> f64 {
        match Self::gating_block_count_and_energy_multiple(s) {
            Ok((above_thresh_counter, gated_loudness)) => {
                energy_to_loudness(gated_loudness / above_thresh_counter as f64)
            }
            Err(HistoryError::NoBlocksAboveThreshold) => -f64::INFINITY,
            Err(HistoryError::RelativeThresholdIsNan) => f64::NAN,
        }
    }

    pub fn gating_block_count_and_energy(&self) -> Result<(u64, f64), HistoryError> {
        Self::gating_block_count_and_energy_multiple(&[self])
    }

    pub fn gating_block_count_and_energy_multiple(s: &[&Self]) -> Result<(u64, f64), HistoryError> {
        Self::iter_gating_block_count_and_energy(s).and_then(|iter| {
            let (above_thresh_counter, gated_loudness) = iter.fold(
                (0u64, 0.0f64),
                |(total_count, total_loudness), (count, loudness)| {
                    (total_count + count, total_loudness + loudness)
                },
            );

            if above_thresh_counter == 0 {
                Err(HistoryError::NoBlocksAboveThreshold)
            } else {
                Ok((above_thresh_counter, gated_loudness))
            }
        })
    }

    pub fn relative_threshold(&self) -> f64 {
        let (above_thresh_counter, relative_threshold) = self.calc_relative_threshold();

        if above_thresh_counter == 0 {
            return -70.0;
        }

        if relative_threshold.is_nan() {
            return f64::NAN;
        }

        let relative_gate = -10.0;
        let relative_gate_factor = f64::powf(10.0, relative_gate / 10.0);
        let relative_threshold =
            (relative_threshold / above_thresh_counter as f64) * relative_gate_factor;

        energy_to_loudness(relative_threshold)
    }

    pub fn loudness_range(&self) -> f64 {
        match self {
            // Single-queue logging (the r128meter pattern) uses the cached
            // sorted history instead of re-sorting on every refresh.
            History::Queue(q) => q.loudness_range_cached(),
            History::Histogram(h) => Histogram::loudness_range(&h.0),
        }
    }

    pub fn loudness_range_multiple(s: &[&Self]) -> Result<f64, Error> {
        if s.is_empty() {
            return Ok(0.0);
        }

        match s[0] {
            History::Histogram(ref h) => {
                let mut combined;

                let combined = if s.len() == 1 {
                    &*h.0
                } else {
                    combined = [0; 1000];

                    for h in s {
                        match h {
                            History::Histogram(ref h) => {
                                for (i, o) in Iterator::zip(h.0.iter(), combined.iter_mut()) {
                                    *o += *i;
                                }
                            }
                            _ => return Err(Error::InvalidMode),
                        }
                    }

                    &combined
                };

                Ok(Histogram::loudness_range(combined))
            }
            History::Queue(_) => {
                let mut len = 0;
                for h in s {
                    match h {
                        History::Queue(ref q) => {
                            len += q.queue.len();
                        }
                        _ => return Err(Error::InvalidMode),
                    }
                }

                let mut combined = Vec::with_capacity(len);
                for h in s {
                    match h {
                        History::Queue(ref q) => {
                            let (v1, v2) = q.queue.as_slices();
                            combined.extend_from_slice(v1);
                            combined.extend_from_slice(v2);
                        }
                        _ => return Err(Error::InvalidMode),
                    }
                }

                let mut contains_nan = false;
                combined.sort_unstable_by(|a, b| {
                    if let Some(ord) = a.partial_cmp(b) {
                        ord
                    } else {
                        contains_nan = true;

                        a.is_nan().cmp(&b.is_nan())
                    }
                });

                if contains_nan {
                    return Ok(f64::NAN);
                }

                Ok(Queue::loudness_range(&combined))
            }
        }
    }
}

#[cfg(feature = "c-tests")]
use std::os::raw::c_void;

#[cfg(feature = "c-tests")]
extern "C" {
    pub fn history_init_c();

    pub fn history_create_c(use_histogram: i32, max: usize) -> *mut c_void;

    pub fn history_add_c(history: *mut c_void, energy: f64);

    pub fn history_set_max_size_c(history: *mut c_void, max: usize);

    pub fn history_gated_loudness_c(history: *const c_void) -> f64;

    pub fn history_relative_threshold_c(history: *const c_void) -> f64;

    pub fn history_loudness_range_c(history: *const c_void) -> f64;

    pub fn history_destroy_c(history: *mut c_void);
}

#[cfg(feature = "c-tests")]
#[cfg(test)]
mod tests {
    use super::*;
    use float_eq::float_eq;
    use quickcheck_macros::quickcheck;
    use std::num::NonZeroU16;

    #[derive(Clone, Copy, Debug)]
    struct Energy(f64);

    impl quickcheck::Arbitrary for Energy {
        fn arbitrary(g: &mut quickcheck::Gen) -> Self {
            Energy(crate::utils::tests::gen_float_range(g, -5.0, 1200.0))
        }
    }

    fn init() {
        use std::sync::Once;

        static START: Once = Once::new();

        START.call_once(|| unsafe { history_init_c() });
    }

    #[quickcheck]
    fn compare_c_impl_gated_loudness(
        energy: Vec<Energy>,
        use_histogram: bool,
        max: NonZeroU16,
    ) -> Result<(), String> {
        init();

        let mut hist = History::new(use_histogram, max.get() as usize);
        for e in &energy {
            hist.add(e.0);
        }

        let val = hist.gated_loudness();

        let val_c = unsafe {
            let hist_c = history_create_c(i32::from(use_histogram), max.get() as usize);
            for e in &energy {
                history_add_c(hist_c, e.0);
            }

            let val = history_gated_loudness_c(hist_c);
            history_destroy_c(hist_c);
            val
        };

        if !float_eq!(val, val_c, ulps <= 2) {
            Err(format!("{val} != {val_c}"))
        } else {
            Ok(())
        }
    }

    #[quickcheck]
    fn compare_c_impl_relative_threshold(
        energy: Vec<Energy>,
        use_histogram: bool,
        max: NonZeroU16,
    ) -> Result<(), String> {
        init();

        let mut hist = History::new(use_histogram, max.get() as usize);
        for e in &energy {
            hist.add(e.0);
        }

        let val = hist.relative_threshold();

        let val_c = unsafe {
            let hist_c = history_create_c(i32::from(use_histogram), max.get() as usize);
            for e in &energy {
                history_add_c(hist_c, e.0);
            }

            let val = history_relative_threshold_c(hist_c);
            history_destroy_c(hist_c);
            val
        };

        if !float_eq!(val, val_c, ulps <= 2) {
            Err(format!("{val} != {val_c}"))
        } else {
            Ok(())
        }
    }

    #[quickcheck]
    fn compare_c_impl_loudness_range(
        energy: Vec<Energy>,
        use_histogram: bool,
        max: NonZeroU16,
    ) -> Result<(), String> {
        init();

        let mut hist = History::new(use_histogram, max.get() as usize);
        for e in &energy {
            hist.add(e.0);
        }

        let val = hist.loudness_range();

        let val_c = unsafe {
            let hist_c = history_create_c(i32::from(use_histogram), max.get() as usize);
            for e in &energy {
                history_add_c(hist_c, e.0);
            }

            let val = history_loudness_range_c(hist_c);
            history_destroy_c(hist_c);
            val
        };

        if !float_eq!(val, val_c, ulps <= 2) {
            Err(format!("{val} != {val_c}"))
        } else {
            Ok(())
        }
    }
}
