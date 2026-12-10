/**
 * MIT License
 *
 * Copyright (c) 2017 Thibaut Goetghebuer-Planchon <tessil@gmx.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#ifndef TSL_HTRIE_PREFIX_INDEX_H
#define TSL_HTRIE_PREFIX_INDEX_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace tsl {
namespace detail_htrie_hash {

/**
 * 64-bit rolling FNV-1a fingerprint of a byte string.
 *
 * This fingerprint is only used as an acceleration filter for the prefix
 * searches performed inside a hash node. Correctness never relies on the
 * absence of collisions: every candidate length is afterwards resolved with
 * the canonical array hash lookup, which compares the actual key bytes. The
 * fingerprint is computed over raw bytes (including '\0' and non-ASCII bytes)
 * using unsigned char conversion.
 */
inline std::uint64_t prefix_index_fingerprint(const char* data,
                                              std::size_t size) noexcept {
  std::uint64_t hash = 0xcbf29ce484222325ULL;
  for (std::size_t i = 0; i < size; i++) {
    hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(data[i]));
    hash *= 0x100000001b3ULL;
  }
  return hash;
}

/**
 * Incremental state matching prefix_index_fingerprint() for every prefix of
 * the bytes fed so far: after feeding n bytes, m_hash equals
 * prefix_index_fingerprint(data, n).
 */
class prefix_index_roller {
 public:
  prefix_index_roller() noexcept : m_hash(0xcbf29ce484222325ULL) {}

  void feed(unsigned char byte) noexcept {
    m_hash ^= static_cast<std::uint64_t>(byte);
    m_hash *= 0x100000001b3ULL;
  }

  std::uint64_t hash() const noexcept { return m_hash; }

 private:
  std::uint64_t m_hash;
};

/**
 * Compact open-addressing set of key fingerprints plus the sorted set of key
 * lengths for the keys stored in a single hash node of the hat trie.
 *
 * A prefix query only has to visit the lengths at which the node stores a key
 * (a few tens in the intended workload): the rolling fingerprint of the query
 * prefix is advanced incrementally to each candidate length in one sequential
 * byte pass, and the fingerprint set gives an O(1) average filter per
 * candidate. The original search instead re-hashed every query prefix from
 * scratch, which was quadratic in the URL length.
 *
 * The table stores one slot per distinct fingerprint with a reference count,
 * so two different keys sharing a fingerprint (a collision) are handled
 * correctly. Deleted pairs use tombstones which are compacted by a rehash.
 *
 * The index is an in-memory cache: it is not part of the serialization format
 * and is rebuilt from the canonical tree after deserialization and after
 * bulk prefix deletions. It is maintained incrementally on insert/erase and
 * copied together with the hash node. Read-only queries only touch const
 * state, so concurrent readers of a published table are race free.
 */
class prefix_fingerprint_index {
 public:
  prefix_fingerprint_index() noexcept
      : m_slots(), m_mask(0), m_live_pairs(0), m_tombstones(0) {}

  prefix_fingerprint_index(const prefix_fingerprint_index& other) = default;
  prefix_fingerprint_index(prefix_fingerprint_index&& other) noexcept = default;
  prefix_fingerprint_index& operator=(const prefix_fingerprint_index& other) =
      default;
  prefix_fingerprint_index& operator=(prefix_fingerprint_index&& other) noexcept =
      default;

  bool empty() const noexcept { return m_live_pairs == 0; }

  std::size_t size() const noexcept { return m_live_pairs; }

  /**
   * One distinct key length currently present in the hash node, with the
   * number of keys having that length (lengths are shared by distinct keys).
   * The vector is kept sorted by length so a prefix scan can visit candidate
   * lengths in increasing order (which is also the callback order of
   * for_each_prefix_of).
   */
  struct length_entry {
    std::size_t length;
    std::uint32_t count;
  };

  const std::vector<length_entry>& key_lengths() const noexcept {
    return m_lengths;
  }

  void add_key(const char* key, std::size_t key_size) {
    add_fingerprint(prefix_index_fingerprint(key, key_size));
    add_length(key_size);
  }

  void remove_key(const char* key, std::size_t key_size) {
    remove_fingerprint(prefix_index_fingerprint(key, key_size));
    remove_length(key_size);
  }

  /**
   * Remove a key identified by its already computed fingerprint and length
   * (used when the key bytes have just been erased from the array hash and
   * may no longer be readable).
   */
  void remove_entry(std::uint64_t fingerprint, std::size_t key_size) noexcept {
    remove_fingerprint(fingerprint);
    remove_length(key_size);
  }

  void add_fingerprint(std::uint64_t fingerprint) {
    if (m_slots.empty()) {
      rehash(INITIAL_CAPACITY);
    } else {
      const std::size_t capacity = m_slots.size();
      if (m_live_pairs * 10 >= capacity * MAX_LOAD_NUMERATOR) {
        // Live entries too dense: grow the table (drops tombstones).
        rehash(capacity * GROW_FACTOR);
      } else if ((m_live_pairs + m_tombstones) * 4 >= capacity * 3) {
        // Live entries are sparse but tombstones crowd the probe sequences:
        // compact in place. This also guarantees linear probing always finds
        // an empty slot to terminate on.
        rehash(capacity);
      }
    }

    insert_live(fingerprint, 1);
  }

  void remove_fingerprint(std::uint64_t fingerprint) noexcept {
    if (m_slots.empty()) {
      return;
    }

    std::size_t index = slot_for(fingerprint);
    while (m_slots[index].count != EMPTY_SLOT) {
      slot& current = m_slots[index];
      if (current.count == TOMBSTONE_SLOT) {
        index = (index + 1) & m_mask;
        continue;
      }

      if (current.fingerprint == fingerprint) {
        if (current.count > 1) {
          current.count--;
          return;
        }

        current.fingerprint = 0;
        current.count = TOMBSTONE_SLOT;
        m_live_pairs--;
        m_tombstones++;
        return;
      }

      index = (index + 1) & m_mask;
    }
  }

  bool contains(std::uint64_t fingerprint) const noexcept {
    if (m_slots.empty()) {
      return false;
    }

    std::size_t index = slot_for(fingerprint);
    while (m_slots[index].count != EMPTY_SLOT) {
      const slot& current = m_slots[index];
      if (current.count != TOMBSTONE_SLOT &&
          current.fingerprint == fingerprint) {
        return true;
      }

      index = (index + 1) & m_mask;
    }

    return false;
  }

  void clear() noexcept {
    m_slots.clear();
    m_mask = 0;
    m_live_pairs = 0;
    m_tombstones = 0;
    m_lengths.clear();
  }

  /**
   * Rebuild the index from all the entries of an array hash-like container
   * exposing cbegin()/cend() iterators with key()/key_size().
   */
  template <class ArrayHash>
  void rebuild(const ArrayHash& array_hash) {
    clear();

    const std::size_t nb_elements = array_hash.size();
    if (nb_elements == 0) {
      return;
    }

    std::size_t capacity = INITIAL_CAPACITY;
    while (capacity < required_capacity(nb_elements)) {
      capacity *= GROW_FACTOR;
      if (capacity > MAX_CAPACITY) {
        capacity = MAX_CAPACITY;
        break;
      }
    }

    rehash(capacity);

    for (auto it = array_hash.cbegin(); it != array_hash.cend(); ++it) {
      add_fingerprint(prefix_index_fingerprint(it.key(), it.key_size()));
      m_lengths.push_back(length_entry{it.key_size(), 1});
    }

    // Sort the lengths, merge entries sharing the same length and compact the
    // vector to exactly the number of distinct lengths.
    std::sort(m_lengths.begin(), m_lengths.end(),
              [](const length_entry& lhs, const length_entry& rhs) {
                return lhs.length < rhs.length;
              });

    std::vector<length_entry> merged_lengths;
    merged_lengths.reserve(m_lengths.size());
    for (const length_entry& entry : m_lengths) {
      if (!merged_lengths.empty() &&
          merged_lengths.back().length == entry.length) {
        merged_lengths.back().count++;
      } else {
        merged_lengths.push_back(entry);
      }
    }
    m_lengths.swap(merged_lengths);
  }

 private:
  static const std::uint32_t EMPTY_SLOT = 0;
  static const std::uint32_t TOMBSTONE_SLOT =
      std::numeric_limits<std::uint32_t>::max();
  static const std::size_t INVALID_INDEX =
      std::numeric_limits<std::size_t>::max();
  static const std::size_t INITIAL_CAPACITY = 16;
  static const std::size_t GROW_FACTOR = 2;
  // Keep the live load factor at or below 0.7.
  static const std::size_t MAX_LOAD_NUMERATOR = 7;  // live * 10 >= cap * 7
  static const std::size_t MAX_CAPACITY =
      std::numeric_limits<std::size_t>::max() / 2;

  struct slot {
    std::uint64_t fingerprint = 0;
    std::uint32_t count = EMPTY_SLOT;
  };

  static std::size_t required_capacity(std::size_t nb_elements) noexcept {
    // capacity >= nb_elements / 0.7, rounded up.
    std::size_t required = (nb_elements * 10 + 6) / 7;
    return required < INITIAL_CAPACITY ? INITIAL_CAPACITY : required;
  }

  static std::uint64_t mix_fingerprint(std::uint64_t value) noexcept {
    // SplitMix64 finalizer: gives the open-addressing table a uniform slot
    // distribution even if the rolling fingerprint has correlated low bits.
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31;
    return value;
  }

  std::size_t slot_for(std::uint64_t fingerprint) const noexcept {
    return static_cast<std::size_t>(mix_fingerprint(fingerprint)) & m_mask;
  }

  void rehash(std::size_t new_capacity) {
    std::vector<slot> old_slots;
    old_slots.swap(m_slots);

    m_slots.assign(new_capacity, slot());
    m_mask = new_capacity - 1;
    m_live_pairs = 0;
    m_tombstones = 0;

    for (const slot& old : old_slots) {
      if (old.count != EMPTY_SLOT && old.count != TOMBSTONE_SLOT) {
        insert_live(old.fingerprint, old.count);
      }
    }
  }

  void insert_live(std::uint64_t fingerprint, std::uint32_t count) {
    std::size_t index = slot_for(fingerprint);
    std::size_t tombstone_index = INVALID_INDEX;

    while (m_slots[index].count != EMPTY_SLOT) {
      slot& current = m_slots[index];
      if (current.count == TOMBSTONE_SLOT) {
        if (tombstone_index == INVALID_INDEX) {
          tombstone_index = index;
        }
      } else if (current.fingerprint == fingerprint) {
        current.count += count;
        return;
      }

      index = (index + 1) & m_mask;
    }

    std::size_t target =
        (tombstone_index != INVALID_INDEX) ? tombstone_index : index;
    m_slots[target].fingerprint = fingerprint;
    m_slots[target].count = count;
    m_live_pairs++;
    if (tombstone_index != INVALID_INDEX) {
      m_tombstones--;
    }
  }

  void add_length(std::size_t key_size) {
    // m_lengths stays sorted by length.
    for (std::vector<length_entry>::iterator it = m_lengths.begin();
         it != m_lengths.end(); ++it) {
      if (it->length == key_size) {
        it->count++;
        return;
      }
      if (it->length > key_size) {
        m_lengths.insert(it, length_entry{key_size, 1});
        return;
      }
    }

    m_lengths.push_back(length_entry{key_size, 1});
  }

  void remove_length(std::size_t key_size) noexcept {
    for (std::vector<length_entry>::iterator it = m_lengths.begin();
         it != m_lengths.end(); ++it) {
      if (it->length != key_size) {
        continue;
      }

      if (it->count > 1) {
        it->count--;
      } else {
        m_lengths.erase(it);
      }
      return;
    }
  }

  std::vector<slot> m_slots;
  std::size_t m_mask;
  std::size_t m_live_pairs;
  std::size_t m_tombstones;
  std::vector<length_entry> m_lengths;
};

}  // namespace detail_htrie_hash
}  // namespace tsl

#endif  // TSL_HTRIE_PREFIX_INDEX_H
