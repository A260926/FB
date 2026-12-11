use rand::{rngs::SmallRng, Rng, SeedableRng};
use serde::{de::Deserializer, ser::Serializer, Deserialize, Serialize};
use std::{cmp, fmt, iter, mem, ops, vec};

/// Given population and sample sizes, returns true if this element is in the sample. Without replacement.
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct SampleTotal {
	total: usize,
	samples: usize,
	picked: usize,
	i: usize,
}
impl SampleTotal {
	/// Create a `SampleTotal` that will provide a sample of size `samples` of a population of size `total`.
	pub fn new(total: usize, samples: usize) -> Self {
		assert!(total >= samples);
		Self {
			total,
			samples,
			picked: 0,
			i: 0,
		}
	}

	/// Returns whether or not to this value is in the sample
	pub fn sample<R: Rng>(&mut self, rng: &mut R) -> bool {
		let sample = rng.gen_range(0, self.total - self.i) < (self.samples - self.picked);
		self.i += 1;
		if sample {
			self.picked += 1;
		}
		sample
	}
}
impl Drop for SampleTotal {
	fn drop(&mut self) {
		assert_eq!(self.picked, self.samples);
	}
}

/// The held observations plus the configured sample limit.
///
/// Serialized as the same `(capacity, items)` tuple as the previous
/// `FixedCapVec` so existing snapshots deserialize unchanged. Unlike
/// `FixedCapVec`, the backing `Vec` is grown lazily: no capacity is allocated
/// ahead of the elements actually held, which keeps idle endpoints cheap.
#[derive(Clone)]
struct Reservoir<T> {
	items: Vec<T>,
	capacity: usize,
}
impl<T> Reservoir<T> {
	fn new(capacity: usize) -> Self {
		Self {
			items: Vec::new(),
			capacity,
		}
	}
	fn len(&self) -> usize {
		self.items.len()
	}
	fn capacity(&self) -> usize {
		self.capacity
	}
}
impl<T> fmt::Debug for Reservoir<T>
where
	T: fmt::Debug,
{
	fn fmt(&self, f: &mut fmt::Formatter) -> Result<(), fmt::Error> {
		self.items.fmt(f)
	}
}
impl<T> Serialize for Reservoir<T>
where
	T: Serialize,
{
	fn serialize<S>(&self, serializer: S) -> Result<S::Ok, S::Error>
	where
		S: Serializer,
	{
		<(usize, &Vec<T>)>::serialize(&(self.capacity, &self.items), serializer)
	}
}
impl<'de, T> Deserialize<'de> for Reservoir<T>
where
	T: Deserialize<'de>,
{
	fn deserialize<D>(deserializer: D) -> Result<Self, D::Error>
	where
		D: Deserializer<'de>,
	{
		// Old snapshots were written as `(capacity, vec)` with the vec padded
		// out to capacity; take the elements as they are and keep the limit in
		// `capacity`, leaving allocation lazy.
		<(usize, Vec<T>)>::deserialize(deserializer)
			.map(|(capacity, items)| Self { capacity, items })
	}
}

/// Move `need` uniformly chosen elements out of `items` as a new vec, using a
/// partial Fisher–Yates shuffle. Every `need`-sized subset is equally likely.
fn take_sample<T, R: Rng>(mut items: Vec<T>, need: usize, rng: &mut R) -> Vec<T> {
	debug_assert!(need <= items.len());
	for pos in 0..need {
		let idx = rng.gen_range(pos, items.len());
		items.swap(pos, idx);
	}
	items.truncate(need);
	items
}

/// [Reservoir sampling](https://en.wikipedia.org/wiki/Reservoir_sampling). Without replacement, and the returned order is unstable.
///
/// Each instance holds a uniform sample of at most `samples` of the values
/// pushed to it. Merging two instances yields the same distribution as a
/// single reservoir drawn over the concatenation of both streams, whether or
/// not either side had filled up, and whether or not the result continues to
/// receive values afterwards.
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct SampleUnstable<T> {
	reservoir: Reservoir<T>,
	i: usize,
}
impl<T> SampleUnstable<T> {
	/// Create a `SampleUnstable` that will provide a sample of size `samples`.
	pub fn new(samples: usize) -> Self {
		Self {
			reservoir: Reservoir::new(samples),
			i: 0,
		}
	}

	/// "Visit" this element
	pub fn push<R: Rng>(&mut self, t: T, rng: &mut R) {
		if self.reservoir.len() < self.reservoir.capacity() {
			self.reservoir.items.push(t);
		} else {
			// Algorithm R: the element at zero-based position `self.i` replaces
			// a reservoir slot with probability `capacity / (self.i + 1)`, so
			// the random index is drawn over the `self.i + 1` positions seen
			// including this one.
			let idx = rng.gen_range(0, self.i + 1);
			if idx < self.reservoir.capacity() {
				self.reservoir.items[idx] = t;
			}
		}
		self.i += 1;
	}
}
impl<T> IntoIterator for SampleUnstable<T> {
	type Item = T;
	type IntoIter = vec::IntoIter<T>;

	fn into_iter(self) -> vec::IntoIter<T> {
		self.reservoir.items.into_iter()
	}
}
impl<T> iter::Sum for SampleUnstable<T> {
	fn sum<I>(iter: I) -> Self
	where
		I: Iterator<Item = Self>,
	{
		let mut total = Self::new(0);
		for sample in iter {
			total += sample;
		}
		total
	}
}
impl<T> ops::Add for SampleUnstable<T> {
	type Output = Self;

	fn add(mut self, other: Self) -> Self {
		self += other;
		self
	}
}
impl<T> ops::AddAssign for SampleUnstable<T> {
	fn add_assign(&mut self, mut other: Self) {
		// `Self::new(0)` is the empty identity used by `Sum`.
		if self.reservoir.capacity() == 0 {
			if other.reservoir.capacity() == 0 {
				// Neither side can hold values, but the observed counts are
				// still meaningful metadata and must accumulate.
				self.i += other.i;
				return;
			}
			*self = other;
			return;
		}
		let (m, n) = (self.i, other.i);
		let capacity = self.reservoir.capacity();
		if m + n <= capacity {
			// Every observation is physically present in the two reservoirs, so
			// concatenate rather than sample: nothing is lost and no random draw
			// can ask for an element that isn't there.
			self.reservoir.items.append(&mut other.reservoir.items);
			self.i = m + n;
			return;
		}
		// Both reservoirs are uniform samples of their own streams. To build a
		// uniform sample of the union, first allocate output slots to the two
		// streams as if drawing `capacity` balls without replacement from an
		// urn containing `m` balls of one colour and `n` of the other. The
		// resulting per-stream counts are hypergeometric, i.e. exactly the
		// counts in a simple random sample of the union, and never exceed the
		// number of elements held on either side.
		let mut rng = SmallRng::from_entropy();
		let (mut from_self, mut from_other) = (0usize, 0usize);
		for drawn in 0..capacity {
			let remaining = m + n - drawn;
			if rng.gen_range(0, remaining) < m - from_self {
				from_self += 1;
			} else {
				from_other += 1;
			}
		}
		// Equal capacities (the supported configuration, including snapshots
		// restored with their original limit) always satisfy these bounds; the
		// clamps keep mismatched limits panic-free instead.
		let (avail_self, avail_other) = (self.reservoir.items.len(), other.reservoir.items.len());
		if from_self > avail_self {
			let shortfall = from_self - avail_self;
			from_self = avail_self;
			from_other = cmp::min(avail_other, from_other + shortfall);
		}
		if from_other > avail_other {
			let shortfall = from_other - avail_other;
			from_other = avail_other;
			from_self = cmp::min(avail_self, from_self + shortfall);
		}
		let self_items = mem::take(&mut self.reservoir.items);
		let other_items = mem::take(&mut other.reservoir.items);
		let mut items = take_sample(self_items, from_self, &mut rng);
		items.extend(take_sample(other_items, from_other, &mut rng));
		self.reservoir.items = items;
		self.i = m + n;
	}
}

#[cfg(test)]
mod test {
	use super::*;
	use std::collections::HashMap;

	/// Assert per-position retention counts match uniform retention
	/// probability `runs * k / n`. Uses aggregate tests rather than a tight
	/// fixed tolerance at every position: a chi-square for uniformity of the
	/// marginals, and an early-vs-late comparison that specifically catches the
	/// monotone, position-dependent bias a faulty reservoir produces.
	fn assert_uniform_retention(retained: &[usize], runs: usize, k: usize, n: usize) {
		assert_eq!(retained.len(), n);
		let p = k as f64 / n as f64;
		let expected = runs as f64 * p;
		let mean = retained.iter().sum::<usize>() as f64 / n as f64;
		assert!(
			(mean - expected).abs() < 0.05 * expected,
			"overall sample size drifted: mean retention {} vs expected {}",
			mean,
			expected
		);
		let chi: f64 = retained
			.iter()
			.map(|&c| {
				let d = c as f64 - expected;
				d * d / expected
			})
			.sum();
		let df = (n - 1) as f64;
		let threshold = df + 6.0 * (2.0 * df).sqrt();
		assert!(
			chi < threshold,
			"chi-square {} exceeds {}: per-position retention is not uniform",
			chi,
			threshold
		);
		let half = n / 2;
		let early = retained[..half].iter().sum::<usize>() as f64 / half as f64;
		let late = retained[half..].iter().sum::<usize>() as f64 / (n - half) as f64;
		// Positions within a run are negatively correlated, so treating them as
		// independent overestimates the standard error of the difference.
		let var = expected * (1.0 - p);
		let diff_se = (var * (1.0 / half as f64 + 1.0 / (n - half) as f64)).sqrt();
		assert!(
			(early - late).abs() < 6.0 * diff_se,
			"early positions retained {} times on average vs {} for late ones (diff se {})",
			early,
			late,
			diff_se
		);
	}

	#[test]
	fn sample_without_replacement() {
		let total = 6;
		let samples = 2;

		let mut hash = HashMap::new();
		for _ in 0..1_000_000 {
			let mut res = Vec::with_capacity(samples);
			let mut x = SampleTotal::new(total, samples);
			for i in 0..total {
				if x.sample(&mut rand::thread_rng()) {
					res.push(i);
				}
			}
			*hash.entry(res).or_insert(0) += 1;
		}
		println!("{:#?}", hash);
	}

	#[test]
	fn sample_unstable() {
		let total = 6;
		let samples = 2;

		let mut hash = HashMap::new();
		for _ in 0..1_000_000 {
			let mut x = SampleUnstable::new(samples);
			for i in 0..total {
				x.push(i, &mut rand::thread_rng());
			}
			*hash.entry(x.into_iter().collect::<Vec<_>>()).or_insert(0) += 1;
		}
		println!("{:#?}", hash);
	}

	#[test]
	fn push_is_uniform_over_every_position() {
		// Every stream position must be retained with probability k/n, the
		// earliest ones included. Regression test for the off-by-one that used
		// `gen_range(0, self.i)` and under-retained early elements.
		let n = 400;
		let k = 32;
		let runs = 40_000;
		let mut retained = vec![0usize; n];
		for _ in 0..runs {
			let mut x = SampleUnstable::new(k);
			for i in 0..n {
				x.push(i, &mut rand::thread_rng());
			}
			for v in x {
				retained[v] += 1;
			}
		}
		assert_uniform_retention(&retained, runs, k, n);
	}

	#[test]
	fn merge_matches_a_single_reservoir() {
		// Merging per-worker reservoirs must give every request, regardless of
		// which worker saw it, the same retention probability k/(m+n).
		let (m, n) = (1200usize, 2800usize);
		let k = 32usize;
		let runs = 40_000;
		let total = m + n;
		let mut retained = vec![0usize; total];
		let mut compositions = Vec::new();
		for _ in 0..runs {
			let mut a = SampleUnstable::new(k);
			for v in 0..m {
				a.push(v, &mut rand::thread_rng());
			}
			let mut b = SampleUnstable::new(k);
			for v in m..total {
				b.push(v, &mut rand::thread_rng());
			}
			let merged = a + b;
			let mut from_a = 0;
			for v in merged {
				if v < m {
					from_a += 1;
				}
				retained[v] += 1;
			}
			compositions.push(from_a);
		}
		assert_uniform_retention(&retained, runs, k, total);
		// The old deterministic seed produced the identical composition on
		// every run; the merge must actually sample.
		let distinct: std::collections::HashSet<_> = compositions.iter().collect();
		assert!(
			distinct.len() > 1,
			"merge composition never varies: {:?}",
			compositions
		);
		let mean_composition = compositions.iter().sum::<usize>() as f64 / runs as f64;
		let expected_composition = f64::from(k as u32) * (m as f64) / (total as f64);
		assert!(
			(mean_composition - expected_composition).abs() < 0.2,
			"mean composition {} vs expected {}",
			mean_composition,
			expected_composition
		);
	}

	#[test]
	fn merge_never_panics_and_keeps_every_value_while_unfilled() {
		// Any combination of empty / partially filled reservoirs merges without
		// panicking and loses nothing while the combined size is below cap.
		let cap = 32usize;
		for &(a, b) in &[
			(0usize, 0usize),
			(0, 5),
			(5, 0),
			(1, 1),
			(10, 20),
			(31, 1),
			(32, 0),
			(0, 32),
		] {
			let mut x = SampleUnstable::new(cap);
			for v in 0..a {
				x.push(v, &mut rand::thread_rng());
			}
			let mut y = SampleUnstable::new(cap);
			for v in 0..b {
				y.push(v + a, &mut rand::thread_rng());
			}
			let merged = x + y;
			assert_eq!(merged.i, a + b);
			if a + b <= cap {
				let mut values = merged.into_iter().collect::<Vec<_>>();
				values.sort_unstable();
				assert_eq!(
					values,
					(0..a + b).collect::<Vec<_>>(),
					"lost a value merging {} and {}",
					a,
					b
				);
			}
		}

		// Zero-capacity reservoirs, including both sides empty.
		let mut x = SampleUnstable::new(0);
		let y = SampleUnstable::<u64>::new(0);
		x += y;
		assert_eq!(x.into_iter().count(), 0);
		let mut x = SampleUnstable::new(0);
		let mut y = SampleUnstable::new(0);
		for v in 0..10u64 {
			x.push(v, &mut rand::thread_rng());
			y.push(v, &mut rand::thread_rng());
		}
		let merged = x + y;
		assert_eq!(merged.i, 20);
		assert_eq!(merged.into_iter().count(), 0);
	}

	#[test]
	fn merge_then_push_stays_uniform() {
		// A merged sample that keeps receiving requests must remain a uniform
		// sample of the whole stream, including requests seen after the merge.
		let k = 16usize;
		let n = 800usize;
		let runs = 20_000;
		let split = 300usize;
		let mut retained = vec![0usize; n];
		for _ in 0..runs {
			let mut a = SampleUnstable::new(k);
			for v in 0..split {
				a.push(v, &mut rand::thread_rng());
			}
			let mut b = SampleUnstable::new(k);
			for v in split..split + 100 {
				b.push(v, &mut rand::thread_rng());
			}
			let mut merged = a + b;
			for v in split + 100..n {
				merged.push(v, &mut rand::thread_rng());
			}
			for v in merged {
				retained[v] += 1;
			}
		}
		assert_uniform_retention(&retained, runs, k, n);
	}

	#[test]
	fn repeated_merges_cover_the_whole_stream() {
		// Folding many shards, more than once, must retain every shard at its
		// fair share rather than starving any of them.
		let shards = 8usize;
		let per_shard = 500usize;
		let k = 32usize;
		let runs = 10_000;
		let mut retained = vec![0usize; 2 * shards * per_shard];
		for _ in 0..runs {
			let mut merged = SampleUnstable::new(0);
			for s in 0..shards {
				let mut x = SampleUnstable::new(k);
				for v in 0..per_shard {
					x.push(s * per_shard + v, &mut rand::thread_rng());
				}
				merged += x;
			}
			// Merge a second time with another round of shards.
			let mut again = merged;
			for s in 0..shards {
				let mut x = SampleUnstable::new(k);
				for v in 0..per_shard {
					x.push(
						shards * per_shard + s * per_shard + v,
						&mut rand::thread_rng(),
					);
				}
				again += x;
			}
			for v in again {
				retained[v] += 1;
			}
		}
		let total = 2 * shards * per_shard;
		assert_uniform_retention(&retained, runs, k, total);
	}

	#[test]
	fn cloned_sample_keeps_growing() {
		// A snapshot taken before the reservoir filled up must retain the
		// original sample limit instead of being frozen at the clone length.
		let cap = 32usize;
		let mut original = SampleUnstable::new(cap);
		for v in 0..5u64 {
			original.push(v, &mut rand::thread_rng());
		}
		let mut copy = original.clone();
		for v in 5..1005u64 {
			original.push(v, &mut rand::thread_rng());
			copy.push(v, &mut rand::thread_rng());
		}
		assert_eq!(original.into_iter().count(), cap);
		assert_eq!(copy.i, 1005);
		assert_eq!(copy.into_iter().count(), cap);
	}

	#[test]
	fn snapshot_keeps_its_capacity_and_history() {
		use serde::de::value::{Error as ValueError, SeqDeserializer, TupleDeserializer};
		use serde::de::IntoDeserializer;

		// Simulate an on-disk snapshot written by the old implementation:
		// the reservoir field is a `(capacity, items)` tuple.
		let cap = 32usize;
		let items: Vec<u64> = (0..7).collect();
		let tuple = TupleDeserializer::<(_, _), ValueError>::new((
			cap.into_deserializer(),
			SeqDeserializer::new(items.iter().copied()).into_deserializer(),
		));
		let reservoir: Reservoir<u64> =
			<Reservoir<u64> as Deserialize>::deserialize(tuple).unwrap();
		assert_eq!(reservoir.capacity(), cap);
		assert_eq!(reservoir.len(), 7);

		// Sampling continues under the original limit and count.
		let mut sample = SampleUnstable { reservoir, i: 7 };
		for v in 7..1000u64 {
			sample.push(v, &mut rand::thread_rng());
		}
		assert_eq!(sample.reservoir.capacity(), cap);
		assert_eq!(sample.into_iter().count(), cap);
	}
}
