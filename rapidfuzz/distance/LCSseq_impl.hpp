/* SPDX-License-Identifier: MIT */
/* Copyright © 2022-present Max Bachmann */

#include <limits>
#include <rapidfuzz/details/Matrix.hpp>
#include <rapidfuzz/details/PatternMatchVector.hpp>
#include <rapidfuzz/details/common.hpp>
#include <rapidfuzz/details/distance.hpp>
#include <rapidfuzz/details/intrinsics.hpp>
#include <rapidfuzz/details/simd.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <rapidfuzz/details/types.hpp>

namespace rapidfuzz {
namespace detail {

/**
 * Sound upper bound on the LCS length used to reject clearly dissimilar strings before running
 * the O(|s1|/64 * |s2|) bit-parallel sweep.
 *
 * The LCS contains at most min(count of c in s1, count of c in s2) occurrences of every
 * distinct character c, so summing that minimum over all characters is an upper bound on the
 * LCS. Characters are grouped into a fixed number of buckets; equal characters always share a
 * bucket, so collisions can only make the bound coarser, never wrong. The cached counts are
 * computed once when the scorer is built, while the counts of the compared string are
 * accumulated into a small local scratch buffer. The bound is therefore a pure function of its
 * inputs: no allocation and no shared mutable state.
 *
 * Counts saturate at `saturate`. Clipping two counts at the same value can only lower their
 * minimum, so the bound stays valid (just weaker) for arbitrarily long strings.
 */
class LCSseqCharacterCountBound {
public:
    static constexpr size_t bucket_count = 4096;
    static constexpr size_t bucket_shift = 64 - 12; /* log2(bucket_count) */
    /* counts are clipped here; clipping both sides equally keeps the bound sound */
    static constexpr uint32_t saturate = 0xFFFF;

    LCSseqCharacterCountBound() : query_counts_()
    {}

    template <typename InputIt1>
    void insert(InputIt1 first1, InputIt1 last1)
    {
        for (auto iter = first1; iter != last1; ++iter) {
            size_t b = bucket(*iter);
            if (query_counts_[b] != saturate) ++query_counts_[b];
        }
    }

    template <typename InputIt2>
    size_t upper_bound(InputIt2 first2, InputIt2 last2) const
    {
        /* Local scratch on the stack: no allocation and no shared mutable state, so the
         * bound is safe to compute concurrently. */
        std::array<uint32_t, bucket_count> text_counts = {};

        size_t bound = 0;
        for (auto iter = first2; iter != last2; ++iter) {
            size_t b = bucket(*iter);
            if (text_counts[b] < query_counts_[b]) ++bound;
            if (text_counts[b] != saturate) ++text_counts[b];
        }
        return bound;
    }

private:
    /* All element types are normalised through int64_t first, so equal characters of
     * different signedness map to the same bucket. */
    template <typename CharT>
    static size_t bucket(CharT ch)
    {
        uint64_t key = static_cast<uint64_t>(static_cast<int64_t>(ch));
        return static_cast<size_t>((key * UINT64_C(0x9E3779B97F4A7C15)) >> bucket_shift);
    }

    std::array<uint32_t, bucket_count> query_counts_;
};

/**
 * Pattern match map with one contiguous bit row per distinct character.
 *
 * The general purpose BlockPatternMatchVector stores characters outside 0..255 in rows that are
 * interleaved per group of 4 blocks, so a lookup for a single character has to walk a hash map
 * and the row pointer is only valid within that group. For the cached scorers, where the same
 * pattern is compared against a whole pool of strings, it pays off to instead store one
 * contiguous row of all pattern bits per distinct character. The lookup then becomes a single
 * indexed load (for code points below 0x10000) or one short hash probe, and the inner sweep
 * reads a plain sequential array.
 *
 * This mirrors what the sweep needs and is independent of the SIMD layout, so it never affects
 * the existing BlockPatternMatchVector / MultiLCSseq code.
 */
template <typename CharT1>
class LCSseqFlatPatternMap {
public:
    /* One byte character types only need a 256 entry direct table; wider types index the full
     * basic multilingual plane directly and hash the (rare) code points above it. */
    static constexpr size_t direct_size = (sizeof(CharT1) == 1) ? 256 : (1 << 16);

    LCSseqFlatPatternMap() : m_words(0), m_mask(0), m_distinct(0), m_direct(), m_hash_keys(), m_hash_rows()
    {}

    template <typename InputIt1>
    void build(InputIt1 first1, InputIt1 last1)
    {
        size_t len = static_cast<size_t>(std::distance(first1, last1));
        m_words = (len + 63) / 64;
        m_distinct = 0;
        m_rows.clear();
        m_direct.assign(direct_size, 0);
        size_t cap = 16;
        while (cap < len * 2 + 16) cap <<= 1;
        m_mask = cap - 1;
        m_hash_keys.assign(cap, 0);
        m_hash_rows.assign(cap, 0);

        size_t i = 0;
        for (auto iter = first1; iter != last1; ++iter, ++i) {
            uint64_t key = static_cast<uint64_t>(static_cast<int64_t>(*iter));
            uint32_t idx = 0;
            if (key < direct_size) {
                idx = m_direct[key];
                if (!idx) {
                    idx = ++m_distinct;
                    m_direct[key] = static_cast<uint32_t>(idx);
                    m_rows.resize(static_cast<size_t>(m_distinct) * m_words, 0);
                }
            }
            else {
                size_t p = hash_slot(key) & m_mask;
                while (m_hash_keys[p]) {
                    if (m_hash_keys[p] == key + 1) {
                        idx = m_hash_rows[p];
                        break;
                    }
                    p = (p + 1) & m_mask;
                }
                if (!idx) {
                    idx = ++m_distinct;
                    m_hash_keys[p] = key + 1;
                    m_hash_rows[p] = idx;
                    m_rows.resize(static_cast<size_t>(m_distinct) * m_words, 0);
                }
            }
            m_rows[static_cast<size_t>(idx - 1) * m_words + i / 64] |= UINT64_C(1) << (i % 64);
        }
    }

    size_t words() const noexcept
    {
        return m_words;
    }

    /* pointer to the contiguous row of all pattern bits for `ch`, or nullptr if absent */
    template <typename CharT>
    const uint64_t* row(CharT ch) const noexcept
    {
        uint64_t key = static_cast<uint64_t>(static_cast<int64_t>(ch));
        if (key < direct_size) {
            uint32_t idx = m_direct[key];
            return idx ? &m_rows[static_cast<size_t>(idx - 1) * m_words] : nullptr;
        }
        size_t p = hash_slot(key) & m_mask;
        while (m_hash_keys[p]) {
            if (m_hash_keys[p] == key + 1) return &m_rows[static_cast<size_t>(m_hash_rows[p] - 1) * m_words];
            p = (p + 1) & m_mask;
        }
        return nullptr;
    }

private:
    static size_t hash_slot(uint64_t key)
    {
        uint64_t mixed = key * UINT64_C(0x9E3779B97F4A7C15);
        return static_cast<size_t>(mixed ^ (mixed >> 32));
    }

    size_t m_words;
    size_t m_mask;
    size_t m_distinct;
    std::vector<uint32_t> m_direct;
    std::vector<uint64_t> m_hash_keys;
    std::vector<uint32_t> m_hash_rows;
    std::vector<uint64_t> m_rows;
};

template <bool RecordMatrix>
struct LCSseqResult;

template <>
struct LCSseqResult<true> {
    ShiftedBitMatrix<uint64_t> S;

    size_t sim;
};

template <>
struct LCSseqResult<false> {
    size_t sim;
};

template <bool RecordMatrix>
LCSseqResult<true>& getMatrixRef(LCSseqResult<RecordMatrix>& res)
{
#if RAPIDFUZZ_IF_CONSTEXPR_AVAILABLE
    return res;
#else
    // this is a hack since the compiler doesn't know early enough that
    // this is never called when the types differ.
    // On C++17 this properly uses if constexpr
    assert(RecordMatrix);
    return reinterpret_cast<LCSseqResult<true>&>(res);
#endif
}

/*
 * An encoded mbleven model table.
 *
 * Each 8-bit integer represents an edit sequence, with using two
 * bits for a single operation.
 *
 * Each Row of 8 integers represent all possible combinations
 * of edit sequences for a gived maximum edit distance and length
 * difference between the two strings, that is below the maximum
 * edit distance
 *
 *   0x1 = 01 = DELETE,
 *   0x2 = 10 = INSERT
 *
 * 0x5 -> DEL + DEL
 * 0x6 -> DEL + INS
 * 0x9 -> INS + DEL
 * 0xA -> INS + INS
 */
static constexpr std::array<std::array<uint8_t, 6>, 14> lcs_seq_mbleven2018_matrix = {{
    /* max edit distance 1 */
    {0},
    /* case does not occur */ /* len_diff 0 */
    {0x01},                   /* len_diff 1 */
    /* max edit distance 2 */
    {0x09, 0x06}, /* len_diff 0 */
    {0x01},       /* len_diff 1 */
    {0x05},       /* len_diff 2 */
    /* max edit distance 3 */
    {0x09, 0x06},       /* len_diff 0 */
    {0x25, 0x19, 0x16}, /* len_diff 1 */
    {0x05},             /* len_diff 2 */
    {0x15},             /* len_diff 3 */
    /* max edit distance 4 */
    {0x96, 0x66, 0x5A, 0x99, 0x69, 0xA5}, /* len_diff 0 */
    {0x25, 0x19, 0x16},                   /* len_diff 1 */
    {0x65, 0x56, 0x95, 0x59},             /* len_diff 2 */
    {0x15},                               /* len_diff 3 */
    {0x55},                               /* len_diff 4 */
}};

template <typename InputIt1, typename InputIt2>
size_t lcs_seq_mbleven2018(const Range<InputIt1>& s1, const Range<InputIt2>& s2, size_t score_cutoff)
{
    auto len1 = s1.size();
    auto len2 = s2.size();
    assert(len1 != 0);
    assert(len2 != 0);

    if (len1 < len2) return lcs_seq_mbleven2018(s2, s1, score_cutoff);

    auto len_diff = len1 - len2;
    size_t max_misses = len1 + len2 - 2 * score_cutoff;
    size_t ops_index = (max_misses + max_misses * max_misses) / 2 + len_diff - 1;
    auto& possible_ops = lcs_seq_mbleven2018_matrix[ops_index];
    size_t max_len = 0;

    for (uint8_t ops : possible_ops) {
        auto iter_s1 = s1.begin();
        auto iter_s2 = s2.begin();
        size_t cur_len = 0;

        if (!ops) break;

        while (iter_s1 != s1.end() && iter_s2 != s2.end()) {
            if (*iter_s1 != *iter_s2) {
                if (!ops) break;
                if (ops & 1)
                    iter_s1++;
                else if (ops & 2)
                    iter_s2++;
#if defined(__GNUC__) && !defined(__clang__) && !defined(__ICC) && __GNUC__ < 10
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wconversion"
#endif
                ops >>= 2;
#if defined(__GNUC__) && !defined(__clang__) && !defined(__ICC) && __GNUC__ < 10
#    pragma GCC diagnostic pop
#endif
            }
            else {
                cur_len++;
                iter_s1++;
                iter_s2++;
            }
        }

        max_len = std::max(max_len, cur_len);
    }

    return (max_len >= score_cutoff) ? max_len : 0;
}

#ifdef RAPIDFUZZ_SIMD
template <typename VecType, typename InputIt, int _lto_hack = RAPIDFUZZ_LTO_HACK>
void lcs_simd(Range<size_t*> scores, const BlockPatternMatchVector& block, const Range<InputIt>& s2,
              size_t score_cutoff) noexcept
{
#    ifdef RAPIDFUZZ_AVX2
    using namespace simd_avx2;
#    elif defined(RAPIDFUZZ_NEON)
    using namespace simd_neon;
#    else
    using namespace simd_sse2;
#    endif
    auto score_iter = scores.begin();
    static constexpr size_t vecs = native_simd<uint64_t>::size;
    assert(block.size() % vecs == 0);

    static constexpr size_t interleaveCount = 3;

    size_t cur_vec = 0;
    for (; cur_vec + interleaveCount * vecs <= block.size(); cur_vec += interleaveCount * vecs) {
        std::array<native_simd<VecType>, interleaveCount> S;
        unroll<size_t, interleaveCount>([&](size_t j) { S[j] = static_cast<VecType>(-1); });

        for (const auto& ch : s2) {
            unroll<size_t, interleaveCount>([&](size_t j) {
                native_simd<VecType> Matches(block.get_row(cur_vec + j * vecs, ch));
                native_simd<VecType> u = S[j] & Matches;
                S[j] = (S[j] + u) | (S[j] - u);
            });
        }

        unroll<size_t, interleaveCount>([&](size_t j) {
            auto counts = popcount(~S[j]);
            unroll<size_t, counts.size()>([&](size_t i) {
                *score_iter = (counts[i] >= score_cutoff) ? static_cast<size_t>(counts[i]) : 0;
                score_iter++;
            });
        });
    }

    for (; cur_vec < block.size(); cur_vec += vecs) {
        native_simd<VecType> S = static_cast<VecType>(-1);

        for (const auto& ch : s2) {
            native_simd<VecType> Matches(block.get_row(cur_vec, ch));
            native_simd<VecType> u = S & Matches;
            S = (S + u) | (S - u);
        }

        auto counts = popcount(~S);
        unroll<size_t, counts.size()>([&](size_t i) {
            *score_iter = (counts[i] >= score_cutoff) ? static_cast<size_t>(counts[i]) : 0;
            score_iter++;
        });
    }
}

#endif

template <size_t N, bool RecordMatrix, typename PMV, typename InputIt1, typename InputIt2>
auto lcs_unroll(const PMV& block, const Range<InputIt1>&, const Range<InputIt2>& s2, size_t score_cutoff = 0)
    -> LCSseqResult<RecordMatrix>
{
    static constexpr size_t group_size = PMV::group_size;
    static constexpr bool extended_ascii_only = PMV::template extended_ascii_only<iter_value_t<InputIt2>>();
    static constexpr size_t row_count = (N + group_size - 1) / group_size;

    uint64_t S[N];
    unroll<size_t, N>([&](size_t i) { S[i] = ~UINT64_C(0); });

    LCSseqResult<RecordMatrix> res;
    RAPIDFUZZ_IF_CONSTEXPR (RecordMatrix) {
        auto& res_ = getMatrixRef(res);
        res_.S = ShiftedBitMatrix<uint64_t>(s2.size(), N, ~UINT64_C(0));
    }

    auto iter_s2 = s2.begin();
    for (size_t i = 0; i < s2.size(); ++i) {
        uint64_t carry = 0;
        /* 1 byte characters are read using get, which allows GCC to fold the row offset into the loads */
        const uint64_t* PM_rows[row_count] = {};
        unroll<size_t, extended_ascii_only ? 0 : row_count>(
            [&](size_t row) { PM_rows[row] = block.get_row(row * group_size, *iter_s2); });

        static constexpr size_t unroll_factor = 3;
        for (unsigned int j = 0; j < N / unroll_factor; ++j) {
            unroll<size_t, unroll_factor>([&](size_t word_) {
                size_t word = word_ + j * unroll_factor;
                uint64_t Matches = extended_ascii_only ? block.get(word, *iter_s2)
                                                       : PM_rows[word / group_size][word % group_size];
                uint64_t u = S[word] & Matches;
                uint64_t x = addc64(S[word], u, carry, &carry);
                S[word] = x | (S[word] - u);

                RAPIDFUZZ_IF_CONSTEXPR (RecordMatrix) {
                    auto& res_ = getMatrixRef(res);
                    res_.S[i][word] = S[word];
                }
            });
        }

        unroll<size_t, N % unroll_factor>([&](size_t word_) {
            size_t word = word_ + N / unroll_factor * unroll_factor;
            uint64_t Matches = extended_ascii_only ? block.get(word, *iter_s2)
                                                   : PM_rows[word / group_size][word % group_size];
            uint64_t u = S[word] & Matches;
            uint64_t x = addc64(S[word], u, carry, &carry);
            S[word] = x | (S[word] - u);

            RAPIDFUZZ_IF_CONSTEXPR (RecordMatrix) {
                auto& res_ = getMatrixRef(res);
                res_.S[i][word] = S[word];
            }
        });

        iter_s2++;
    }

    res.sim = 0;
    unroll<size_t, N>([&](size_t i) { res.sim += popcount(~S[i]); });

    if (res.sim < score_cutoff) res.sim = 0;

    return res;
}

/**
 * implementation is following the paper Bit-Parallel LCS-length Computation Revisited
 * from Heikki Hyyrö
 *
 * The paper refers to s1 as m and s2 as n
 */
template <bool RecordMatrix, typename PMV, typename InputIt1, typename InputIt2>
auto lcs_blockwise(const PMV& PM, const Range<InputIt1>& s1, const Range<InputIt2>& s2,
                   size_t score_cutoff = 0) -> LCSseqResult<RecordMatrix>
{
    assert(score_cutoff <= s1.size());
    assert(score_cutoff <= s2.size());

    size_t word_size = sizeof(uint64_t) * 8;
    size_t words = PM.size();
    /* The LCS sweep scratch buffer. Keep it on the stack for the common sizes so the hot
     * comparison loop never touches the heap; only fall back to a vector for very long
     * patterns (more than lcs_stack_words 64 bit blocks). */
    static constexpr size_t lcs_stack_words = 64;
    uint64_t stack_S[lcs_stack_words];
    std::vector<uint64_t> heap_S;
    uint64_t* S = stack_S;
    if (words <= lcs_stack_words) {
        std::fill_n(stack_S, words, ~UINT64_C(0));
    }
    else {
        heap_S.assign(words, ~UINT64_C(0));
        S = heap_S.data();
    }

    size_t band_width_left = s1.size() - score_cutoff;
    size_t band_width_right = s2.size() - score_cutoff;

    LCSseqResult<RecordMatrix> res;
    RAPIDFUZZ_IF_CONSTEXPR (RecordMatrix) {
        auto& res_ = getMatrixRef(res);
        size_t full_band = band_width_left + 1 + band_width_right;
        size_t full_band_words = std::min(words, full_band / word_size + 2);
        res_.S = ShiftedBitMatrix<uint64_t>(s2.size(), full_band_words, ~UINT64_C(0));
    }

    /* first_block is the index of the first block in Ukkonen band. */
    size_t first_block = 0;
    /* last_block is exclusive; the highest pattern index that can still take part in an
     * alignment reaching score_cutoff after processing row "row" is (row + 1) + band_width_left.
     * That index is inclusive, so the block containing it has to be part of the band even when
     * the index is a multiple of word_size - otherwise the last word is skipped and the score
     * can be underestimated (e.g. exactly when score_cutoff equals the true LCS length). */
    size_t last_block = std::min(words, (band_width_left + 1) / word_size + 1);
    auto iter_s2 = s2.begin();
    for (size_t row = 0; row < s2.size(); ++row) {
        uint64_t carry = 0;

        RAPIDFUZZ_IF_CONSTEXPR (RecordMatrix) {
            auto& res_ = getMatrixRef(res);
            res_.S.set_offset(row, static_cast<ptrdiff_t>(first_block * word_size));
        }

        for (size_t word = first_block; word < last_block;) {
            const uint64_t* PM_row = PM.get_row(word, *iter_s2);
            size_t group_end = last_block;
            RAPIDFUZZ_IF_CONSTEXPR (!PMV::template extended_ascii_only<iter_value_t<InputIt2>>())
                group_end = std::min(last_block, (word / PMV::group_size + 1) * PMV::group_size);

            for (; word < group_end; ++word) {
                const uint64_t Matches = *PM_row++;
                uint64_t Stemp = S[word];

                uint64_t u = Stemp & Matches;

                uint64_t x = addc64(Stemp, u, carry, &carry);
                S[word] = x | (Stemp - u);

                RAPIDFUZZ_IF_CONSTEXPR (RecordMatrix) {
                    auto& res_ = getMatrixRef(res);
                    res_.S[row][word - first_block] = S[word];
                }
            }
        }

        if (row > band_width_right) first_block = (row - band_width_right) / word_size;

        /* highest still relevant pattern index is row + 1 + band_width_left (inclusive) */
        if (row + 1 + band_width_left < s1.size())
            last_block = std::min(words, (row + 1 + band_width_left) / word_size + 1);
        else
            last_block = words;

        /* Early exit: the LCS of s1 and the processed prefix of s2 is exactly popcount(~S). It
         * can grow by at most one per remaining character of s2, so if
         *     lcs(prefix) + (remaining characters of s2) < score_cutoff
         * the full LCS can never reach the cutoff and the sweep can stop. Only done when no
         * bit matrix is recorded (the editops path needs every row). Checking every few rows
         * keeps the popcount overhead small. */
        RAPIDFUZZ_IF_CONSTEXPR (!RecordMatrix) {
            if ((row & 7) == 7 && row + 1 < s2.size()) {
                size_t lcs_prefix = 0;
                for (size_t i = 0; i < words; ++i)
                    lcs_prefix += popcount(~S[i]);
                if (lcs_prefix + (s2.size() - row - 1) < score_cutoff) {
                    res.sim = 0;
                    return res;
                }
            }
        }

        iter_s2++;
    }

    res.sim = 0;
    for (size_t i = 0; i < words; ++i)
        res.sim += popcount(~S[i]);

    if (res.sim < score_cutoff) res.sim = 0;

    return res;
}

template <typename PMV, typename InputIt1, typename InputIt2>
size_t longest_common_subsequence(const PMV& PM, const Range<InputIt1>& s1, const Range<InputIt2>& s2,
                                  size_t score_cutoff)
{
    assert(score_cutoff <= s1.size());
    assert(score_cutoff <= s2.size());

    size_t word_size = sizeof(uint64_t) * 8;
    size_t words = PM.size();
    size_t band_width_left = s1.size() - score_cutoff;
    size_t band_width_right = s2.size() - score_cutoff;
    size_t full_band = band_width_left + 1 + band_width_right;
    size_t full_band_words = std::min(words, full_band / word_size + 2);

    if (full_band_words < words) return lcs_blockwise<false>(PM, s1, s2, score_cutoff).sim;

    auto nr = ceil_div(s1.size(), 64);
    switch (nr) {
    case 0: return 0;
    case 1: return lcs_unroll<1, false>(PM, s1, s2, score_cutoff).sim;
    case 2: return lcs_unroll<2, false>(PM, s1, s2, score_cutoff).sim;
    case 3: return lcs_unroll<3, false>(PM, s1, s2, score_cutoff).sim;
    case 4: return lcs_unroll<4, false>(PM, s1, s2, score_cutoff).sim;
    case 5: return lcs_unroll<5, false>(PM, s1, s2, score_cutoff).sim;
    case 6: return lcs_unroll<6, false>(PM, s1, s2, score_cutoff).sim;
    case 7: return lcs_unroll<7, false>(PM, s1, s2, score_cutoff).sim;
    case 8: return lcs_unroll<8, false>(PM, s1, s2, score_cutoff).sim;
    default: return lcs_blockwise<false>(PM, s1, s2, score_cutoff).sim;
    }
}

template <typename InputIt1, typename InputIt2>
size_t longest_common_subsequence(const Range<InputIt1>& s1, const Range<InputIt2>& s2, size_t score_cutoff)
{
    if (s1.empty()) return 0;
    if (s1.size() <= 64) return longest_common_subsequence(PatternMatchVector(s1), s1, s2, score_cutoff);

    return longest_common_subsequence(BlockPatternMatchVector(s1), s1, s2, score_cutoff);
}

template <typename InputIt1, typename InputIt2>
size_t lcs_seq_similarity(const BlockPatternMatchVector& block, Range<InputIt1> s1, Range<InputIt2> s2,
                          size_t score_cutoff)
{
    auto len1 = s1.size();
    auto len2 = s2.size();

    if (score_cutoff > len1 || score_cutoff > len2) return 0;

    size_t max_misses = len1 + len2 - 2 * score_cutoff;

    /* no edits are allowed */
    if (max_misses == 0 || (max_misses == 1 && len1 == len2)) return s1 == s2 ? len1 : 0;

    if (max_misses < abs_diff(len1, len2)) return 0;

    // do this first, since we can not remove any affix in encoded form
    if (max_misses >= 5) return longest_common_subsequence(block, s1, s2, score_cutoff);

    /* common affix does not effect Levenshtein distance */
    StringAffix affix = remove_common_affix(s1, s2);
    size_t lcs_sim = affix.prefix_len + affix.suffix_len;
    if (!s1.empty() && !s2.empty()) {
        size_t adjusted_cutoff = score_cutoff >= lcs_sim ? score_cutoff - lcs_sim : 0;
        lcs_sim += lcs_seq_mbleven2018(s1, s2, adjusted_cutoff);
    }

    return (lcs_sim >= score_cutoff) ? lcs_sim : 0;
}

/**
 * Bit-parallel LCS length against a flat pattern map (one contiguous row per character).
 *
 * This is the same Hyyrö recurrence as lcs_blockwise, but the character row is a plain
 * sequential pointer instead of a per-group map entry. It uses the same (corrected) Ukkonen
 * band and the same sound early exit, so it produces identical results.
 */
template <typename InputIt2, typename CharT1>
size_t lcs_flat(const LCSseqFlatPatternMap<CharT1>& PM, size_t len1, const Range<InputIt2>& s2,
                size_t score_cutoff)
{
    assert(score_cutoff <= len1);
    assert(score_cutoff <= s2.size());

    size_t words = PM.words();
    static constexpr size_t lcs_stack_words = 64;
    uint64_t stack_S[lcs_stack_words];
    std::vector<uint64_t> heap_S;
    uint64_t* S = stack_S;
    if (words <= lcs_stack_words) {
        std::fill_n(stack_S, words, ~UINT64_C(0));
    }
    else {
        heap_S.assign(words, ~UINT64_C(0));
        S = heap_S.data();
    }

    size_t band_width_left = len1 - score_cutoff;
    size_t band_width_right = s2.size() - score_cutoff;

    size_t first_block = 0;
    size_t last_block = std::min(words, (band_width_left + 1) / 64 + 1);

    auto iter_s2 = s2.begin();
    for (size_t row = 0; row < s2.size(); ++row) {
        const uint64_t* PM_row = PM.row(*iter_s2);
        uint64_t carry = 0;
        if (PM_row) {
            for (size_t word = first_block; word < last_block; ++word) {
                uint64_t Stemp = S[word];
                uint64_t u = Stemp & PM_row[word];
                uint64_t x = addc64(Stemp, u, carry, &carry);
                S[word] = x | (Stemp - u);
            }
        }

        if (row > band_width_right) first_block = (row - band_width_right) / 64;

        if (row + 1 + band_width_left < len1)
            last_block = std::min(words, (row + 1 + band_width_left) / 64 + 1);
        else
            last_block = words;

        if ((row & 7) == 7 && row + 1 < s2.size()) {
            size_t lcs_prefix = 0;
            for (size_t i = 0; i < words; ++i)
                lcs_prefix += popcount(~S[i]);
            if (lcs_prefix + (s2.size() - row - 1) < score_cutoff) return 0;
        }

        ++iter_s2;
    }

    size_t sim = 0;
    for (size_t i = 0; i < words; ++i)
        sim += popcount(~S[i]);

    return (sim >= score_cutoff) ? sim : 0;
}

template <typename InputIt1, typename InputIt2, typename CharT1>
size_t lcs_seq_similarity_flat(const LCSseqFlatPatternMap<CharT1>& PM, Range<InputIt1> s1,
                               Range<InputIt2> s2, size_t score_cutoff)
{
    auto len1 = s1.size();
    auto len2 = s2.size();

    if (score_cutoff > len1 || score_cutoff > len2) return 0;

    size_t max_misses = len1 + len2 - 2 * score_cutoff;

    /* no edits are allowed */
    if (max_misses == 0 || (max_misses == 1 && len1 == len2)) return s1 == s2 ? len1 : 0;

    if (max_misses < abs_diff(len1, len2)) return 0;

    /* the flat map encodes the full s1, so the common affix cannot be removed here */
    if (max_misses >= 5) return lcs_flat(PM, len1, s2, score_cutoff);

    /* common affix does not effect Levenshtein distance */
    StringAffix affix = remove_common_affix(s1, s2);
    size_t lcs_sim = affix.prefix_len + affix.suffix_len;
    if (!s1.empty() && !s2.empty()) {
        size_t adjusted_cutoff = score_cutoff >= lcs_sim ? score_cutoff - lcs_sim : 0;
        lcs_sim += lcs_seq_mbleven2018(s1, s2, adjusted_cutoff);
    }

    return (lcs_sim >= score_cutoff) ? lcs_sim : 0;
}

template <typename InputIt1, typename InputIt2>
size_t lcs_seq_similarity(Range<InputIt1> s1, Range<InputIt2> s2, size_t score_cutoff)
{
    auto len1 = s1.size();
    auto len2 = s2.size();

    // Swapping the strings so the second string is shorter
    if (len1 < len2) return lcs_seq_similarity(s2, s1, score_cutoff);

    if (score_cutoff > len1 || score_cutoff > len2) return 0;

    size_t max_misses = len1 + len2 - 2 * score_cutoff;

    /* no edits are allowed */
    if (max_misses == 0 || (max_misses == 1 && len1 == len2)) return s1 == s2 ? len1 : 0;

    if (max_misses < abs_diff(len1, len2)) return 0;

    /* common affix does not effect Levenshtein distance */
    StringAffix affix = remove_common_affix(s1, s2);
    size_t lcs_sim = affix.prefix_len + affix.suffix_len;
    if (s1.size() && s2.size()) {
        size_t adjusted_cutoff = score_cutoff >= lcs_sim ? score_cutoff - lcs_sim : 0;
        if (max_misses < 5)
            lcs_sim += lcs_seq_mbleven2018(s1, s2, adjusted_cutoff);
        else
            lcs_sim += longest_common_subsequence(s1, s2, adjusted_cutoff);
    }

    return (lcs_sim >= score_cutoff) ? lcs_sim : 0;
}

/**
 * @brief recover alignment from bitparallel Levenshtein matrix
 */
template <typename InputIt1, typename InputIt2>
Editops recover_alignment(const Range<InputIt1>& s1, const Range<InputIt2>& s2,
                          const LCSseqResult<true>& matrix, StringAffix affix)
{
    size_t len1 = s1.size();
    size_t len2 = s2.size();
    size_t dist = len1 + len2 - 2 * matrix.sim;
    Editops editops(dist);
    editops.set_src_len(len1 + affix.prefix_len + affix.suffix_len);
    editops.set_dest_len(len2 + affix.prefix_len + affix.suffix_len);

    if (dist == 0) return editops;

#ifndef NDEBUG
    size_t band_width_right = s2.size() - matrix.sim;
#endif

    auto col = len1;
    auto row = len2;

    while (row && col) {
        /* Deletion */
        if (matrix.S.test_bit(row - 1, col - 1)) {
            assert(dist > 0);
            assert(static_cast<ptrdiff_t>(col) >=
                   static_cast<ptrdiff_t>(row) - static_cast<ptrdiff_t>(band_width_right));
            dist--;
            col--;
            editops[dist].type = EditType::Delete;
            editops[dist].src_pos = col + affix.prefix_len;
            editops[dist].dest_pos = row + affix.prefix_len;
        }
        else {
            row--;

            /* Insertion */
            if (row && !(matrix.S.test_bit(row - 1, col - 1))) {
                assert(dist > 0);
                dist--;
                editops[dist].type = EditType::Insert;
                editops[dist].src_pos = col + affix.prefix_len;
                editops[dist].dest_pos = row + affix.prefix_len;
            }
            /* Match */
            else {
                col--;
                assert(s1[col] == s2[row]);
            }
        }
    }

    while (col) {
        dist--;
        col--;
        editops[dist].type = EditType::Delete;
        editops[dist].src_pos = col + affix.prefix_len;
        editops[dist].dest_pos = row + affix.prefix_len;
    }

    while (row) {
        dist--;
        row--;
        editops[dist].type = EditType::Insert;
        editops[dist].src_pos = col + affix.prefix_len;
        editops[dist].dest_pos = row + affix.prefix_len;
    }

    return editops;
}

template <typename InputIt1, typename InputIt2>
LCSseqResult<true> lcs_matrix(const Range<InputIt1>& s1, const Range<InputIt2>& s2)
{
    size_t nr = ceil_div(s1.size(), 64);
    switch (nr) {
    case 0:
    {
        LCSseqResult<true> res;
        res.sim = 0;
        return res;
    }
    case 1: return lcs_unroll<1, true>(PatternMatchVector(s1), s1, s2);
    case 2: return lcs_unroll<2, true>(BlockPatternMatchVector(s1), s1, s2);
    case 3: return lcs_unroll<3, true>(BlockPatternMatchVector(s1), s1, s2);
    case 4: return lcs_unroll<4, true>(BlockPatternMatchVector(s1), s1, s2);
    case 5: return lcs_unroll<5, true>(BlockPatternMatchVector(s1), s1, s2);
    case 6: return lcs_unroll<6, true>(BlockPatternMatchVector(s1), s1, s2);
    case 7: return lcs_unroll<7, true>(BlockPatternMatchVector(s1), s1, s2);
    case 8: return lcs_unroll<8, true>(BlockPatternMatchVector(s1), s1, s2);
    default: return lcs_blockwise<true>(BlockPatternMatchVector(s1), s1, s2);
    }
}

template <typename InputIt1, typename InputIt2>
Editops lcs_seq_editops(Range<InputIt1> s1, Range<InputIt2> s2)
{
    /* prefix and suffix are no-ops, which do not need to be added to the editops */
    StringAffix affix = remove_common_affix(s1, s2);

    return recover_alignment(s1, s2, lcs_matrix(s1, s2), affix);
}

class LCSseq : public SimilarityBase<LCSseq, size_t, 0, std::numeric_limits<int64_t>::max()> {
    friend SimilarityBase<LCSseq, size_t, 0, std::numeric_limits<int64_t>::max()>;
    friend NormalizedMetricBase<LCSseq>;

    template <typename InputIt1, typename InputIt2>
    static size_t maximum(const Range<InputIt1>& s1, const Range<InputIt2>& s2)
    {
        return std::max(s1.size(), s2.size());
    }

    template <typename InputIt1, typename InputIt2>
    static size_t _similarity(const Range<InputIt1>& s1, const Range<InputIt2>& s2, size_t score_cutoff,
                              size_t)
    {
        return lcs_seq_similarity(s1, s2, score_cutoff);
    }
};

} // namespace detail
} // namespace rapidfuzz
