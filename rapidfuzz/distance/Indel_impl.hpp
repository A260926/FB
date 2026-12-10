/* SPDX-License-Identifier: MIT */
/* Copyright © 2022-present Max Bachmann */

#include <rapidfuzz/details/PatternMatchVector.hpp>
#include <rapidfuzz/details/Range.hpp>
#include <rapidfuzz/details/common.hpp>
#include <rapidfuzz/details/distance.hpp>
#include <rapidfuzz/details/intrinsics.hpp>
#include <rapidfuzz/distance/LCSseq.hpp>

#include <array>

namespace rapidfuzz {
namespace detail {

/**
 * @brief smallest LCS length that can still result in an indel distance within score_cutoff
 *
 * The indel distance is `maximum - 2 * lcs_sim`, so a distance `<= score_cutoff` requires
 * `lcs_sim >= (maximum - score_cutoff) / 2`. Passing this exact bound as the LCS score_cutoff
 * results in the narrowest possible band, while never changing the returned value: when the
 * LCS is shorter, `maximum - 2 * lcs_sim` is above `score_cutoff` either way.
 */
static inline size_t indel_lcs_cutoff(size_t maximum, size_t score_cutoff)
{
    return maximum > score_cutoff ? (maximum - score_cutoff + 1) / 2 : 0;
}

/**
 * @brief fixed size character histogram used to reject impossible comparisons early
 *
 * The longest common subsequence of s1 and s2 cannot be longer than the number of characters the
 * two strings have in common at most, which is bounded by
 * `sum over characters c of min(count_s1(c), count_s2(c))`. Only using a fixed number of buckets
 * merges different characters, and since `min(a + b, c + d) >= min(a, c) + min(b, d)` this can only
 * increase the bound, so it stays a valid upper bound. Characters are canonicalized the same way as
 * the pattern match vector does, so that values which compare equal across differently sized or
 * signed character types (e.g. the byte 0xFF and the code point 255) land in the same bucket.
 */
static constexpr size_t indel_prefilter_buckets = 256;
/* below this length the histogram is not worth its cost, the LCS is cheap anyway */
static constexpr size_t indel_prefilter_min_length = 96;

using IndelPrefilterBuckets = std::array<uint32_t, indel_prefilter_buckets>;

template <typename CharT>
static inline uint64_t indel_prefilter_key(CharT ch) noexcept
{
    uint64_t key = static_cast<uint64_t>(ch);
    /* 1 byte character types are always stored in the extended ascii table */
    if (sizeof(CharT) == 1) key &= UINT64_C(0xFF);
    return key;
}

static inline size_t indel_prefilter_bucket(uint64_t key) noexcept
{
    key &= UINT64_C(0xFFFFFFFF);
    key ^= key >> 16;
    key *= UINT64_C(0x7feb352d);
    key ^= key >> 15;
    key *= UINT64_C(0x846ca68b);
    key ^= key >> 16;
    return static_cast<size_t>(key & (indel_prefilter_buckets - 1));
}

template <typename InputIt>
static inline void indel_prefilter_insert(IndelPrefilterBuckets& buckets, const Range<InputIt>& s) noexcept
{
    for (const auto& ch : s)
        buckets[indel_prefilter_bucket(indel_prefilter_key(ch))]++;
}

static inline size_t indel_prefilter_upper_bound(const IndelPrefilterBuckets& a,
                                                 const IndelPrefilterBuckets& b) noexcept
{
    size_t bound = 0;
    for (size_t i = 0; i < indel_prefilter_buckets; ++i)
        bound += std::min(a[i], b[i]);
    return bound;
}

template <typename InputIt1, typename InputIt2>
size_t indel_distance(const BlockPatternMatchVector& block, const Range<InputIt1>& s1,
                      const Range<InputIt2>& s2, size_t score_cutoff)
{
    size_t maximum = s1.size() + s2.size();
    size_t lcs_cutoff = indel_lcs_cutoff(maximum, score_cutoff);

    if (lcs_cutoff > 0 && maximum >= indel_prefilter_min_length) {
        IndelPrefilterBuckets buckets1{};
        IndelPrefilterBuckets buckets2{};
        indel_prefilter_insert(buckets1, s1);
        indel_prefilter_insert(buckets2, s2);
        if (indel_prefilter_upper_bound(buckets1, buckets2) < lcs_cutoff) return score_cutoff + 1;
    }

    size_t lcs_sim = lcs_seq_similarity(block, s1, s2, lcs_cutoff);
    size_t dist = maximum - 2 * lcs_sim;
    return (dist <= score_cutoff) ? dist : score_cutoff + 1;
}

template <typename InputIt1, typename InputIt2>
double indel_normalized_distance(const BlockPatternMatchVector& block, const Range<InputIt1>& s1,
                                 const Range<InputIt2>& s2, double score_cutoff)
{
    size_t maximum = s1.size() + s2.size();
    size_t cutoff_distance = static_cast<size_t>(std::ceil(static_cast<double>(maximum) * score_cutoff));
    size_t dist = indel_distance(block, s1, s2, cutoff_distance);
    double norm_dist = (maximum) ? static_cast<double>(dist) / static_cast<double>(maximum) : 0.0;
    return (norm_dist <= score_cutoff) ? norm_dist : 1.0;
}

template <typename InputIt1, typename InputIt2>
double indel_normalized_similarity(const BlockPatternMatchVector& block, const Range<InputIt1>& s1,
                                   const Range<InputIt2>& s2, double score_cutoff)
{
    double cutoff_score = NormSim_to_NormDist(score_cutoff);
    double norm_dist = indel_normalized_distance(block, s1, s2, cutoff_score);
    double norm_sim = 1.0 - norm_dist;
    return (norm_sim >= score_cutoff) ? norm_sim : 0.0;
}

class Indel : public DistanceBase<Indel, size_t, 0, std::numeric_limits<int64_t>::max()> {
    friend DistanceBase<Indel, size_t, 0, std::numeric_limits<int64_t>::max()>;
    friend NormalizedMetricBase<Indel>;

    template <typename InputIt1, typename InputIt2>
    static size_t maximum(const Range<InputIt1>& s1, const Range<InputIt2>& s2)
    {
        return s1.size() + s2.size();
    }

    template <typename InputIt1, typename InputIt2>
    static size_t _distance(const Range<InputIt1>& s1, const Range<InputIt2>& s2, size_t score_cutoff,
                            size_t score_hint)
    {
        size_t maximum = Indel::maximum(s1, s2);
        size_t lcs_cutoff = indel_lcs_cutoff(maximum, score_cutoff);
        size_t lcs_hint = indel_lcs_cutoff(maximum, score_hint);

        if (lcs_cutoff > 0 && maximum >= indel_prefilter_min_length) {
            IndelPrefilterBuckets buckets1{};
            IndelPrefilterBuckets buckets2{};
            indel_prefilter_insert(buckets1, s1);
            indel_prefilter_insert(buckets2, s2);
            if (indel_prefilter_upper_bound(buckets1, buckets2) < lcs_cutoff) return score_cutoff + 1;
        }

        size_t lcs_sim = LCSseq::similarity(s1, s2, lcs_cutoff, lcs_hint);
        size_t dist = maximum - 2 * lcs_sim;
        return (dist <= score_cutoff) ? dist : score_cutoff + 1;
    }
};

} // namespace detail
} // namespace rapidfuzz
