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
	/// The logical capacity — the maximum number of elements retained. This is
	/// independent of `Vec::capacity()`, which is an allocation detail.
	cap: usize,
	vec: Vec<T>,
}
impl<T> FixedCapVec<T> {
	fn new(cap: usize) -> Self {
		// Deliberately do *not* reserve `cap` elements upfront: a large
		// population of sparsely-populated instances would otherwise each pay
		// for a full reservoir's worth of heap. The vector grows as needed by
		// standard amortised growth, and stops at `cap`.
		Self {
			cap,
			vec: Vec::new(),
		}
	}
	fn len(&self) -> usize {
		self.vec.len()
	}
	fn capacity(&self) -> usize {
		self.cap
	}
	fn push(&mut self, t: T) {
		assert!(self.len() < self.cap);
		self.vec.push(t);
		assert!(self.len() <= self.cap);
	}
	fn swap_remove(&mut self, idx: usize) -> T {
		self.vec.swap_remove(idx)
	}
	fn into_iter(self) -> std::vec::IntoIter<T> {
		self.vec.into_iter()
	}
}
impl<T, Idx> std::ops::Index<Idx> for FixedCapVec<T>
where
	Idx: std::slice::SliceIndex<[T]>,
{
	type Output = <Vec<T> as std::ops::Index<Idx>>::Output;
	fn index(&self, index: Idx) -> &Self::Output {
		std::ops::Index::index(&self.vec, index)
	}
}
impl<T, Idx> std::ops::IndexMut<Idx> for FixedCapVec<T>
where
	Idx: std::slice::SliceIndex<[T]>,
{
	fn index_mut(&mut self, index: Idx) -> &mut Self::Output {
		std::ops::IndexMut::index_mut(&mut self.vec, index)
	}
}
impl<T> fmt::Debug for FixedCapVec<T>
where
	T: fmt::Debug,
{
	fn fmt(&self, f: &mut fmt::Formatter) -> Result<(), fmt::Error> {
		self.vec.fmt(f)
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
		<(usize, &Vec<T>)>::serialize(&(self.cap, &self.vec), serializer)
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
		<(usize, Vec<T>)>::deserialize(deserializer).map(|(cap, vec)| Self { cap, vec })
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
		if self.reservoir.len() < self.reservoir.capacity() {
			self.reservoir.push(t);
		} else if self.reservoir.capacity() > 0 {
			// Algorithm R: the (i+1)-th element (0-indexed `i`) replaces a
			// uniformly-chosen one of the `i+1` elements seen so far with
			// probability `capacity / (i+1)`. Drawing over `0..=i` (rather than
			// `0..i`) is essential: with `0..i` the first `capacity` elements
			// (which were inserted unconditionally) are selected slightly less
			// often than later ones, biasing the sample towards recent values.
			let idx = rng.gen_range(0, self.i + 1);
			if idx < self.reservoir.capacity() {
				self.reservoir[idx] = t;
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
	fn sum<I>(iter: I) -> Self
	where
		I: Iterator<Item = Self>,
	{
		let mut iter = iter;
		let mut total = match iter.next() {
			Some(sample) => sample,
			None => Self::new(0),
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
		// A zero-capacity reservoir retains nothing, so there is nothing of its
		// own stream to contribute; adopt the other side's reservoir while
		// still counting everything that was seen.
		if self.reservoir.capacity() == 0 {
			let i = self.i + other.i;
			*self = other;
			self.i = i;
			return;
		}
		if other.reservoir.capacity() == 0 {
			// The other side retains nothing, so there is nothing to merge in;
			// keep our own sample rather than wiping it out.
			self.i += other.i;
			return;
		}

		// The largest reservoir we can form is bounded by whichever side
		// retains less (we cannot conjure up items from a side that dropped
		// them); equal capacities — the common case — are unaffected.
		let capacity = self.reservoir.capacity().min(other.reservoir.capacity());
		let (m, n) = (self.i, other.i);
		let total = m + n;
		let target = capacity.min(total);

		// Merge two uniform reservoirs into a uniform reservoir of the union.
		//
		// Each side's reservoir is a uniform sample of its own stream (sizes
		// `min(m, capacity)` and `min(n, capacity)` respectively). Drawing, at
		// every output slot, one of the *still-unselected* underlying items
		// uniformly — i.e. picking `self` with probability
		// `remaining_self / remaining_total` — yields an exactly uniform
		// sample of the `target` selected items, even when either (or both)
		// inputs are underfull or empty.
		//
		// The RNG is the ambient thread RNG: deriving it deterministically
		// from the sample sizes (as an earlier implementation did) makes every
		// merge of the same shapes identical, which is not a random sample at
		// all.
		let mut rng = rand::thread_rng();
		let mut merged = FixedCapVec::new(capacity);
		let mut remaining_self = m;
		for slot in 0..target {
			let remaining_total = total - slot;
			if rng.gen_range(0, remaining_total) < remaining_self {
				// Both `remaining_self` and the reservoir length are >= 1
				// whenever this branch is taken: no more than `target <=
				// min(capacity, m)` items can ever be taken from this side.
				let idx = rng.gen_range(0, self.reservoir.len());
				merged.push(self.reservoir.swap_remove(idx));
				remaining_self -= 1;
			} else {
				let idx = rng.gen_range(0, other.reservoir.len());
				merged.push(other.reservoir.swap_remove(idx));
			}
		}

		self.reservoir = merged;
		self.i = total;
	}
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
}
