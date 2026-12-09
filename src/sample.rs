use rand::{self, Rng};
use serde::{de::Deserializer, ser::Serializer, Deserialize, Serialize};
use std::{cmp, fmt, iter, ops, slice, vec};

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

/// A buffer that holds at most `cap` elements.
///
/// Unlike a plain `Vec`, the sample limit is part of the type's serialized form
/// so that a deserialized snapshot keeps sampling under its original cap. The
/// backing allocation is grown lazily: an empty or partially filled buffer
/// allocates only for the elements it actually holds.
#[derive(Clone)]
struct FixedCapVec<T> {
	cap: usize,
	vec: Vec<T>,
}
impl<T> FixedCapVec<T> {
	fn new(cap: usize) -> Self {
		// No allocation: the vast majority of instances never fill up.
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
		assert!(self.vec.len() < self.cap);
		self.vec.push(t);
	}
	fn iter(&self) -> slice::Iter<'_, T> {
		self.vec.iter()
	}
	fn into_iter(self) -> vec::IntoIter<T> {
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
		// `Output` is provided by the `Index` supertrait above.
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
		// Wire format is the historical `(capacity, elements)` tuple.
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
		<(usize, Vec<T>)>::deserialize(deserializer).map(|(cap, vec)| {
			assert!(vec.len() <= cap);
			// Keep the snapshot's original sample limit, but do not allocate up
			// to it: the buffer must remain free to grow as new elements arrive.
			Self { cap, vec }
		})
	}
}

/// [Reservoir sampling](https://en.wikipedia.org/wiki/Reservoir_sampling). Without replacement, and the returned order is unstable.
///
/// Every observed element has the same probability of being retained, and while
/// the reservoir is not yet full every element is retained. Two reservoirs built
/// over disjoint streams can be merged (via `+`/`+=`/`sum`) and the result is
/// distributed exactly as a single reservoir sampled over the concatenation of
/// the two streams; the merged reservoir can then keep accepting elements.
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
		if self.reservoir.capacity() == 0 {
			self.i += 1;
			return;
		}
		if self.i < self.reservoir.capacity() {
			// Fill phase: retain everything, giving each early element an equal
			// foothold. After this, `i` is the number of elements observed.
			self.reservoir.push(t);
		} else {
			// Algorithm R: the element just arriving (the (i+1)th, zero-based
			// index i) replaces a uniformly chosen slot with probability
			// capacity / (i + 1). Drawing from [0, i + 1) is essential — a
			// range of [0, i) would leave the earliest elements over-represented.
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

/// Uniformly select `count` distinct positions from `0..len` (selection
/// sampling), returned in ascending order. Every size-`count` subset is
/// equally likely.
fn sampled_positions<R: Rng>(rng: &mut R, len: usize, count: usize) -> Vec<usize> {
	assert!(count <= len);
	let mut chosen = Vec::with_capacity(count);
	let mut selected = 0usize;
	for j in 0..len {
		if rng.gen_range(0, len - j) < count - selected {
			chosen.push(j);
			selected += 1;
		}
	}
	debug_assert_eq!(selected, count);
	chosen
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
	fn add_assign(&mut self, other: Self) {
		// `SampleUnstable::new(0)` is used as a neutral accumulator by `sum`.
		if self.i == 0 && self.reservoir.capacity() == 0 {
			*self = other;
			return;
		}
		assert_eq!(self.reservoir.capacity(), other.reservoir.capacity());
		let (observed_self, observed_other) = (self.i, other.i);
		if observed_other == 0 {
			// The other side observed nothing; nothing to fold in.
			return;
		}
		if observed_self == 0 {
			// We observed nothing, so the other reservoir is already the answer.
			*self = other;
			return;
		}
		let cap = self.reservoir.capacity();
		let (held_self, held_other) = (self.reservoir.len(), other.reservoir.len());
		let kept = cmp::min(cap, held_self + held_other);

		// Draw how many of the `kept` surviving elements come from our stream of
		// `observed_self` observations versus the other stream of
		// `observed_other`. Sequential without-replacement draws with
		// probability remaining_self / (remaining_self + remaining_other) yield
		// the hypergeometric distribution, which is exactly the split a single
		// reservoir over the concatenated streams would produce.
		let mut rng = rand::thread_rng();
		let (mut remaining_self, mut remaining_other) = (observed_self, observed_other);
		let mut take_self = 0usize;
		for _ in 0..kept {
			if rng.gen_range(0, remaining_self + remaining_other) < remaining_self {
				take_self += 1;
				remaining_self -= 1;
			} else {
				remaining_other -= 1;
			}
		}
		let take_other = kept - take_self;

		// Choose *which* slots survive by uniform without-replacement position
		// sampling. Fixed positions (e.g. always keeping the tail) would only be
		// uniform while a reservoir is full: an unfilled reservoir holds its
		// stream's elements deterministically, so fixed positions would decide
		// survivors non-randomly and systematically discard the earliest
		// elements across repeated merges. Randomizing the positions keeps every
		// subset of the observed elements equally likely at every merge.
		// The unfilled case is lossless: then `kept` equals the total held count
		// and every slot is taken.
		let keep_self = sampled_positions(&mut rng, held_self, take_self);
		let keep_other = sampled_positions(&mut rng, held_other, take_other);

		let left = std::mem::take(&mut self.reservoir.vec)
			.into_iter()
			.enumerate();
		let mut merged: Vec<T> = Vec::with_capacity(kept);
		let mut next_self = 0usize;
		for (position, value) in left {
			if next_self < keep_self.len() && keep_self[next_self] == position {
				merged.push(value);
				next_self += 1;
			}
		}
		let mut next_other = 0usize;
		for (position, value) in other.reservoir.vec.into_iter().enumerate() {
			if next_other < keep_other.len() && keep_other[next_other] == position {
				merged.push(value);
				next_other += 1;
			}
		}
		debug_assert_eq!(merged.len(), kept);
		self.reservoir.vec = merged;
		self.i = observed_self + observed_other;
	}
}

#[cfg(test)]
mod test {
	use super::*;
	use rand::SeedableRng;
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
	fn single_reservoir_is_position_uniform() {
		// Every stream position must be retained with probability cap / total.
		let total = 200usize;
		let cap = 32usize;
		let trials = 20_000usize;
		let mut hits = vec![0usize; total];
		let mut rng = rand::rngs::SmallRng::seed_from_u64(0x9e37_79b9);
		for _ in 0..trials {
			let mut x = SampleUnstable::new(cap);
			for i in 0..total {
				x.push(i, &mut rng);
			}
			for v in x {
				hits[v] += 1;
			}
		}
		let expected = cap as f64 / total as f64;
		for (i, &h) in hits.iter().enumerate() {
			let rate = h as f64 / trials as f64;
			assert!(
				(rate - expected).abs() < 0.025,
				"position {} retained at {}, expected {}",
				i,
				rate,
				expected
			);
		}
	}

	#[test]
	fn merge_never_panics_and_keeps_everything_while_unfilled() {
		let mut rng = rand::rngs::SmallRng::seed_from_u64(42);
		for a in 0..40usize {
			for b in 0..40usize {
				let mut x = SampleUnstable::new(32);
				let mut y = SampleUnstable::new(32);
				for i in 0..a {
					x.push(i as f64, &mut rng);
				}
				for i in 0..b {
					y.push(1_000.0 + i as f64, &mut rng);
				}
				let merged = x + y;
				let v: Vec<f64> = merged.into_iter().collect();
				assert_eq!(v.len(), (a + b).min(32));
				if a + b <= 32 {
					// Nothing observed may be dropped before the reservoir fills.
					let expected: f64 = (0..a).map(|i| i as f64).sum::<f64>()
						+ (0..b).map(|i| 1_000.0 + i as f64).sum::<f64>();
					assert_eq!(v.iter().sum::<f64>(), expected);
				}
			}
		}
		// Two empty reservoirs, including the zero-capacity accumulator.
		let merged: SampleUnstable<u64> = vec![SampleUnstable::new(32), SampleUnstable::new(32)]
			.into_iter()
			.sum();
		assert_eq!(merged.into_iter().count(), 0);
		let mut zero = SampleUnstable::<u64>::new(0);
		zero.push(1, &mut rng);
		let merged = zero + SampleUnstable::new(0);
		assert_eq!(merged.into_iter().count(), 0);
	}

	#[test]
	fn merged_sample_matches_direct_reservoir() {
		// Small enough to enumerate every possible retained subset.
		let (m, n, cap) = (3usize, 2usize, 2usize);
		let trials = 200_000usize;
		let mut merged_counts: HashMap<Vec<u64>, usize> = HashMap::new();
		let mut direct_counts: HashMap<Vec<u64>, usize> = HashMap::new();
		let mut rng = rand::rngs::SmallRng::seed_from_u64(0x1234_5678);
		for _ in 0..trials {
			let mut left = SampleUnstable::new(cap);
			for v in 0..m as u64 {
				left.push(v, &mut rng);
			}
			let mut right = SampleUnstable::new(cap);
			for v in m as u64..(m + n) as u64 {
				right.push(v, &mut rng);
			}
			let mut kept = (left + right).into_iter().collect::<Vec<_>>();
			kept.sort_unstable();
			*merged_counts.entry(kept).or_insert(0) += 1;

			let mut direct = SampleUnstable::new(cap);
			for v in 0..(m + n) as u64 {
				direct.push(v, &mut rng);
			}
			let mut kept = direct.into_iter().collect::<Vec<_>>();
			kept.sort_unstable();
			*direct_counts.entry(kept).or_insert(0) += 1;
		}
		// Every size-cap subset of the m + n observations is equally likely.
		let subsets = 10usize; // choose(5, 2)
		let expected = trials as f64 / subsets as f64;
		for counts in &[&merged_counts, &direct_counts] {
			assert_eq!(counts.len(), subsets);
			for c in counts.values() {
				assert!((*c as f64 - expected).abs() < expected * 0.1);
			}
		}
		for (subset, count) in &merged_counts {
			let direct = direct_counts.get(subset).copied().unwrap_or(0);
			assert!((*count as f64 - direct as f64).abs() < expected * 0.1);
		}
	}

	#[test]
	fn repeated_merges_and_continued_sampling_stay_uniform() {
		// Four shards merged in sequence, then the merged reservoir keeps
		// receiving observations; all 300 positions must be equiprobable.
		let shards = 4usize;
		let per_shard = 60usize;
		let extra = 60usize;
		let total = shards * per_shard + extra;
		let cap = 32usize;
		let trials = 6_000usize;
		let mut hits = vec![0usize; total];
		let mut rng = rand::rngs::SmallRng::seed_from_u64(0xdead_beef);
		for _ in 0..trials {
			let mut merged = SampleUnstable::new(cap);
			for s in 0..shards {
				let mut shard = SampleUnstable::new(cap);
				for v in 0..per_shard {
					shard.push((s * per_shard + v) as u64, &mut rng);
				}
				merged += shard;
			}
			for v in shards * per_shard..total {
				merged.push(v as u64, &mut rng);
			}
			assert_eq!(merged.reservoir.len(), cap);
			assert_eq!(merged.i, total);
			for v in merged {
				hits[v as usize] += 1;
			}
		}
		let expected = cap as f64 / total as f64;
		for (i, &h) in hits.iter().enumerate() {
			let rate = h as f64 / trials as f64;
			assert!(
				(rate - expected).abs() < 0.03,
				"position {} retained at {}, expected {}",
				i,
				rate,
				expected
			);
		}
	}

	#[test]
	fn unfilled_shards_merged_then_extended_keep_early_requests_fairly() {
		// The reported regression: sparse shards (each below the cap) are merged
		// and the merged reservoir keeps receiving requests. The earliest
		// requests must not be retained less often than the latest ones.
		let cap = 32usize;
		let shard_sizes = [6usize, 4, 7, 5]; // 22 observed, all below the cap
		let extra = 200usize;
		let total: usize = shard_sizes.iter().sum::<usize>() + extra;
		let trials = 20_000usize;
		let mut hits = vec![0usize; total];
		let mut rng = rand::rngs::SmallRng::seed_from_u64(0x5151_5151);
		for _ in 0..trials {
			let mut merged = SampleUnstable::new(cap);
			let mut next = 0usize;
			for &size in &shard_sizes {
				let mut shard = SampleUnstable::new(cap);
				for _ in 0..size {
					shard.push(next as u64, &mut rng);
					next += 1;
				}
				// Unfilled merges must preserve every observed request.
				let before = merged.reservoir.len() + shard.reservoir.len();
				merged += shard;
				assert_eq!(merged.reservoir.len(), before.min(cap));
			}
			assert_eq!(merged.reservoir.len(), shard_sizes.iter().sum::<usize>());
			for v in next..total {
				merged.push(v as u64, &mut rng);
			}
			assert_eq!(merged.reservoir.len(), cap);
			assert_eq!(merged.i, total);
			for v in merged {
				hits[v as usize] += 1;
			}
		}
		let expected = cap as f64 / total as f64;
		for (i, &h) in hits.iter().enumerate() {
			let rate = h as f64 / trials as f64;
			assert!(
				(rate - expected).abs() < 0.025,
				"position {} retained at {}, expected {}",
				i,
				rate,
				expected
			);
		}
	}

	#[test]
	fn snapshot_clone_keeps_sampling_independently() {
		let cap = 32usize;
		let mut rng = rand::rngs::SmallRng::seed_from_u64(7);
		let mut quiet = SampleUnstable::new(cap);
		for _ in 0..5 {
			quiet.push(rng.gen_range(5.0, 50.0), &mut rng);
		}
		let mut copy = quiet.clone();
		for _ in 0..1_000 {
			let x = rng.gen_range(5.0, 50.0);
			quiet.push(x, &mut rng);
			copy.push(x, &mut rng);
		}
		assert_eq!(quiet.into_iter().count(), cap);
		assert_eq!(copy.into_iter().count(), cap);
	}

	#[test]
	fn legacy_snapshot_layout_is_readable_and_keeps_its_cap() {
		// The historical on-disk form of a reservoir is the tuple
		// `(capacity, elements)`. Feed those exact serde tokens through the
		// real `FixedCapVec::deserialize` so old snapshots stay loadable and
		// retain their original sample limit.
		use serde::de::{DeserializeSeed, Deserializer, SeqAccess, Visitor};
		use std::fmt;

		#[derive(Debug)]
		enum Token {
			Tuple,
			Seq,
			U64(u64),
			F64(f64),
		}
		struct LegacyDeserializer {
			tokens: std::collections::VecDeque<Token>,
		}
		impl LegacyDeserializer {
			fn new() -> Self {
				let mut tokens = std::collections::VecDeque::new();
				tokens.push_back(Token::Tuple);
				tokens.push_back(Token::U64(32));
				tokens.push_back(Token::Seq);
				tokens.push_back(Token::F64(1.0));
				tokens.push_back(Token::F64(2.0));
				tokens.push_back(Token::F64(3.0));
				Self { tokens }
			}
		}
		#[derive(Debug)]
		struct LegacyError(String);
		impl fmt::Display for LegacyError {
			fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
				f.write_str(&self.0)
			}
		}
		impl std::error::Error for LegacyError {}
		impl serde::de::Error for LegacyError {
			fn custom<T: fmt::Display>(msg: T) -> Self {
				LegacyError(msg.to_string())
			}
		}

		// Self-describing value deserializers whose error type is LegacyError,
		// so they compose with the surrounding mock.
		struct UVal(u64);
		struct FVal(f64);
		impl<'de> Deserializer<'de> for UVal {
			type Error = LegacyError;
			fn deserialize_any<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				visitor.visit_u64(self.0)
			}
			fn deserialize_u64<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				visitor.visit_u64(self.0)
			}
			fn deserialize_usize<V: Visitor<'de>>(
				self, visitor: V,
			) -> Result<V::Value, Self::Error> {
				visitor.visit_u64(self.0)
			}
			serde::forward_to_deserialize_any! {
				bool i8 i16 i32 i64 u8 u16 u32 f32 f64 char str string bytes byte_buf option unit
				unit_struct newtype_struct seq tuple tuple_struct map enum struct identifier
				ignored_any
			}
		}
		impl<'de> Deserializer<'de> for FVal {
			type Error = LegacyError;
			fn deserialize_any<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				visitor.visit_f64(self.0)
			}
			fn deserialize_f64<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				visitor.visit_f64(self.0)
			}
			serde::forward_to_deserialize_any! {
				bool i8 i16 i32 i64 u8 u16 u32 u64 usize f32 char str string bytes byte_buf option
				unit unit_struct newtype_struct seq tuple tuple_struct map enum struct identifier
				ignored_any
			}
		}

		impl<'de> SeqAccess<'de> for &mut LegacyDeserializer {
			type Error = LegacyError;
			fn next_element_seed<T: DeserializeSeed<'de>>(
				&mut self, seed: T,
			) -> Result<Option<T::Value>, Self::Error> {
				match self.tokens.front() {
					Some(Token::F64(_)) => match self.tokens.pop_front() {
						Some(Token::F64(f)) => seed.deserialize(FVal(f)).map(Some),
						_ => unreachable!(),
					},
					Some(Token::U64(_)) => match self.tokens.pop_front() {
						Some(Token::U64(u)) => seed.deserialize(UVal(u)).map(Some),
						_ => unreachable!(),
					},
					// The Vec element drives its own deserialize_seq, which pops
					// the marker and then reads the following elements.
					Some(Token::Seq) => seed.deserialize(&mut **self).map(Some),
					_ => Ok(None),
				}
			}
		}
		impl<'de> Deserializer<'de> for &mut LegacyDeserializer {
			type Error = LegacyError;
			fn deserialize_any<V: Visitor<'de>>(self, _: V) -> Result<V::Value, Self::Error> {
				Err(LegacyError("unexpected token".into()))
			}
			fn deserialize_tuple<V: Visitor<'de>>(
				self, len: usize, visitor: V,
			) -> Result<V::Value, Self::Error> {
				assert_eq!(len, 2);
				assert!(matches!(self.tokens.pop_front(), Some(Token::Tuple)));
				visitor.visit_seq(self)
			}
			fn deserialize_seq<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				assert!(matches!(self.tokens.pop_front(), Some(Token::Seq)));
				visitor.visit_seq(self)
			}
			fn deserialize_u64<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				match self.tokens.pop_front() {
					Some(Token::U64(u)) => visitor.visit_u64(u),
					other => Err(LegacyError(format!("expected u64, got {:?}", other))),
				}
			}
			fn deserialize_usize<V: Visitor<'de>>(
				self, visitor: V,
			) -> Result<V::Value, Self::Error> {
				self.deserialize_u64(visitor)
			}
			fn deserialize_f64<V: Visitor<'de>>(self, visitor: V) -> Result<V::Value, Self::Error> {
				match self.tokens.pop_front() {
					Some(Token::F64(f)) => visitor.visit_f64(f),
					other => Err(LegacyError(format!("expected f64, got {:?}", other))),
				}
			}
			serde::forward_to_deserialize_any! {
				bool i8 i16 i32 i64 u8 u16 u32 f32 char str string bytes byte_buf option unit
				unit_struct newtype_struct tuple_struct map enum struct identifier ignored_any
			}
		}

		let mut de = LegacyDeserializer::new();
		let reservoir =
			FixedCapVec::<f64>::deserialize(&mut de).expect("legacy snapshot must decode");
		assert_eq!(reservoir.capacity(), 32);
		assert_eq!(reservoir.len(), 3);
		assert_eq!(
			reservoir.iter().copied().collect::<Vec<_>>(),
			vec![1.0, 2.0, 3.0]
		);

		// A snapshot must keep sampling under its original cap rather than being
		// stuck at the snapshot's length.
		let mut sample = SampleUnstable { reservoir, i: 3 };
		let mut rng = rand::rngs::SmallRng::seed_from_u64(11);
		for _ in 0..1_000 {
			sample.push(rng.gen_range(5.0, 50.0), &mut rng);
		}
		assert_eq!(sample.reservoir.len(), 32);
		assert_eq!(sample.i, 1_003);
	}
}
