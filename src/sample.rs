use rand::{self, Rng};
use serde::{de::Deserializer, ser::Serializer, Deserialize, Serialize};
use std::{fmt, iter, ops, vec};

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

#[derive(Clone)]
struct FixedCapVec<T> {
	values: Vec<T>,
	capacity: usize,
}
impl<T> FixedCapVec<T> {
	fn new(capacity: usize) -> Self {
		// The backing `Vec` is deliberately left unallocated: most samples never
		// grow anywhere near their capacity, and eagerly reserving `capacity`
		// elements for each of a great many samples dominates the memory use.
		Self {
			values: Vec::new(),
			capacity,
		}
	}
	fn len(&self) -> usize {
		self.values.len()
	}
	fn capacity(&self) -> usize {
		self.capacity
	}
	fn push(&mut self, t: T) {
		assert!(self.len() < self.capacity);
		self.values.push(t);
	}
	fn into_iter(self) -> std::vec::IntoIter<T> {
		self.values.into_iter()
	}
}
impl<T, Idx> std::ops::Index<Idx> for FixedCapVec<T>
where
	Idx: std::slice::SliceIndex<[T]>,
{
	type Output = <Vec<T> as std::ops::Index<Idx>>::Output;
	fn index(&self, index: Idx) -> &Self::Output {
		std::ops::Index::index(&self.values, index)
	}
}
impl<T, Idx> std::ops::IndexMut<Idx> for FixedCapVec<T>
where
	Idx: std::slice::SliceIndex<[T]>,
{
	fn index_mut(&mut self, index: Idx) -> &mut Self::Output {
		std::ops::IndexMut::index_mut(&mut self.values, index)
	}
}
impl<T> fmt::Debug for FixedCapVec<T>
where
	T: fmt::Debug,
{
	fn fmt(&self, f: &mut fmt::Formatter) -> Result<(), fmt::Error> {
		self.values.fmt(f)
	}
}
impl<T> Serialize for FixedCapVec<T>
where
	T: Serialize,
{
	fn serialize<S>(&self, serializer: S) -> Result<S::Ok, S::Error>
	where
		S: Serializer,
	{
		<(usize, &Vec<T>)>::serialize(&(self.capacity, &self.values), serializer)
	}
}
impl<'de, T> Deserialize<'de> for FixedCapVec<T>
where
	T: Deserialize<'de>,
{
	fn deserialize<D>(deserializer: D) -> Result<Self, D::Error>
	where
		D: Deserializer<'de>,
	{
		<(usize, Vec<T>)>::deserialize(deserializer).map(|(capacity, values)| {
			// Snapshots serialised by older versions record the sample's limit
			// alongside the values it holds. The limit is authoritative: a sample
			// that was only partly filled keeps filling up to it. (A value list
			// longer than the recorded limit can only come from a corrupt file;
			// honouring the longer list avoids rejecting it outright.)
			let capacity = capacity.max(values.len());
			Self { values, capacity }
		})
	}
}

/// [Reservoir sampling](https://en.wikipedia.org/wiki/Reservoir_sampling). Without replacement, and the returned order is unstable.
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct SampleUnstable<T> {
	reservoir: FixedCapVec<T>,
	i: usize,
}
impl<T> SampleUnstable<T> {
	/// Create a `SampleUnstable` that will provide a sample of size `samples`.
	pub fn new(samples: usize) -> Self {
		Self {
			reservoir: FixedCapVec::new(samples),
			i: 0,
		}
	}

	/// "Visit" this element
	pub fn push<R: Rng>(&mut self, t: T, rng: &mut R) {
		// Algorithm R: once full, each arriving element replaces one of the `i`
		// elements seen so far with probability `capacity / (i + 1)`.
		if self.reservoir.len() < self.reservoir.capacity() {
			self.reservoir.push(t);
		} else if self.reservoir.capacity() > 0 {
			let idx = rng.gen_range(0, self.i + 1);
			if idx < self.reservoir.capacity() {
				self.reservoir.values[idx] = t;
			}
		}
		self.i += 1;
	}
}
impl<T> IntoIterator for SampleUnstable<T> {
	type Item = T;
	type IntoIter = vec::IntoIter<T>;

	fn into_iter(self) -> vec::IntoIter<T> {
		self.reservoir.into_iter()
	}
}
impl<T> iter::Sum for SampleUnstable<T> {
	fn sum<I>(mut iter: I) -> Self
	where
		I: Iterator<Item = Self>,
	{
		let mut total = match iter.next() {
			Some(first) => first,
			None => return Self::new(0),
		};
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
		// Merging must never discard requests: a sample that has seen nothing yet
		// simply adopts the other sample's limit, and when both have limits we
		// honour the more restrictive one. Only the limit of a sample that has
		// actually recorded requests can be meaningfully retained, which keeps
		// snapshots made with an older (smaller) limit sampling at that limit.
		let self_cap = self.reservoir.capacity;
		let other_cap = other.reservoir.capacity;
		let capacity = if self_cap == 0 {
			other_cap
		} else if other_cap == 0 {
			self_cap
		} else {
			self_cap.min(other_cap)
		};
		let (self_seen, other_seen) = (self.i, other.i);
		self.i = self_seen.saturating_add(other_seen);
		self.reservoir.capacity = capacity;
		if capacity == 0 {
			return;
		}

		// Each reservoir is a uniform sample (without replacement) of the
		// requests its shard has processed, so a sample of the union is a uniform
		// sample of the concatenation of both shards' requests. Draw the number of
		// elements contributed by each shard from the hypergeometric distribution
		// over those populations; given those counts, selecting uniformly within
		// each reservoir yields a uniform subset of the concatenated requests.
		// This holds whether the reservoirs are full or still filling up, and it
		// composes: a merged sample is again uniform, so it can keep receiving
		// requests and be merged again.
		let mut rng = rand::thread_rng();
		let keep = capacity.min(self_seen.saturating_add(other_seen));
		let (mut a, mut b) = (self_seen, other_seen);
		let mut from_self = 0;
		for _ in 0..keep {
			if b == 0 || (a > 0 && rng.gen_range(0, a + b) < a) {
				from_self += 1;
				a -= 1;
			} else {
				b -= 1;
			}
		}
		let from_other = keep - from_self;

		// Defensive only: a reservoir can never hold more than it has seen, and
		// `keep` never exceeds either limit, so these clamps should not trigger.
		let from_self = from_self.min(self.reservoir.len());
		let from_other = from_other.min(other.reservoir.len());

		let mut chosen = take_random(&mut self.reservoir.values, from_self, &mut rng);
		chosen.extend(take_random(
			&mut other.reservoir.values,
			from_other,
			&mut rng,
		));
		self.reservoir.values = chosen;
	}
}

/// Move `count` uniformly chosen elements out of `values` and return them.
fn take_random<T, R: Rng>(values: &mut Vec<T>, count: usize, rng: &mut R) -> Vec<T> {
	let len = values.len();
	assert!(count <= len);
	for i in 0..count {
		let j = rng.gen_range(i, len);
		values.swap(i, j);
	}
	values.drain(..count).collect()
}

#[cfg(test)]
mod test {
	use super::*;
	use std::collections::HashMap;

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
	fn merge_panics_on_neither_empty_nor_partial() {
		let mut rng = rand::thread_rng();

		// Both empty.
		let empty: SampleUnstable<f64> = SampleUnstable::new(32);
		let empty2: SampleUnstable<f64> = SampleUnstable::new(32);
		assert_eq!((empty + empty2).into_iter().count(), 0);

		// Empty iterator.
		let none: SampleUnstable<f64> = std::iter::empty::<SampleUnstable<f64>>().sum();
		assert_eq!(none.into_iter().count(), 0);

		// Partial on both sides: every recorded request survives.
		let mut a = SampleUnstable::new(32);
		for i in 0..2 {
			a.push(i, &mut rng);
		}
		let mut b = SampleUnstable::new(32);
		for i in 0..3 {
			b.push(i, &mut rng);
		}
		// One side full and one side partial.
		let mut full = SampleUnstable::new(32);
		for i in 0..40 {
			full.push(i, &mut rng);
		}
		let mut partial = SampleUnstable::new(32);
		for i in 0..5 {
			partial.push(i, &mut rng);
		}
		assert_eq!((a + b).into_iter().count(), 5);
		assert_eq!((full + partial).into_iter().count(), 32);
	}

	#[test]
	fn clone_keeps_sampling() {
		let mut rng = rand::thread_rng();
		let mut original = SampleUnstable::new(32);
		for i in 0..5 {
			original.push(i, &mut rng);
		}
		let mut snapshot = original.clone();
		for i in 0..995 {
			original.push(i, &mut rng);
			snapshot.push(i, &mut rng);
		}
		assert_eq!(original.into_iter().count(), 32);
		assert_eq!(snapshot.into_iter().count(), 32);
	}

	#[test]
	fn merge_is_a_uniform_sample_of_the_union() {
		// A merged sample must be distributed exactly like a sample drawn from all
		// the requests at once, including when neither side has filled up.
		let k = 2;
		let n1 = 3;
		let n2 = 5;
		let runs = 300_000;
		let combos = 28; // C(8, 2)
		let expected = runs as f64 / combos as f64;
		let mut hash = HashMap::new();
		for _ in 0..runs {
			let mut rng = rand::thread_rng();
			let mut a = SampleUnstable::new(k);
			let mut b = SampleUnstable::new(k);
			for i in 0..n1 {
				a.push((0, i), &mut rng);
			}
			for i in 0..n2 {
				b.push((1, i), &mut rng);
			}
			let mut v: Vec<_> = (a + b).into_iter().collect();
			v.sort();
			*hash.entry(v).or_insert(0usize) += 1;
		}
		assert_eq!(hash.len(), combos);
		let chi2: f64 = hash
			.values()
			.map(|&count| (count as f64 - expected) * (count as f64 - expected) / expected)
			.sum();
		// 27 degrees of freedom; a huge bound keeps the test robust while still
		// catching a selection that is not uniform.
		assert!(chi2 < 120.0, "chi2 = {chi2}");
	}
}
