#include "layout_compare.hh"
#include "layout_internal.hh"
#include <algorithm>
#include <cstdint>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace dwarf_layout {
namespace {

// Tri-lattice ordered yes > unknown > no. The compatibility relation is the
// greatest fixpoint of the local constraints, so evaluation starts by assuming
// every pair compatible and only ever moves pairs down the lattice. A deep
// scalar conflict therefore automatically invalidates every union matching
// that depended on it on the next round, without greedy commitments.
enum class Tri { yes, unknown, no };

struct Entry {
    Tri tri = Tri::yes;
    bool seen = false; // reached in the current round
};

struct PairHash {
    std::size_t operator()(const std::pair<std::uint64_t, std::uint64_t> &p)
        const noexcept {
        // 64-bit mix from splitmix64's finalizer, applied to both halves.
        auto mix = [](std::uint64_t x) {
            x += 0x9e3779b97f4a7c15ULL;
            x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
            x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
            return x ^ (x >> 31);
        };
        return static_cast<std::size_t>(mix(p.first) ^
                                        (mix(p.second) + 0x9e3779b97f4a7c15ULL));
    }
};

using PairKey = std::pair<std::uint64_t, std::uint64_t>;
using PairSet = std::unordered_set<PairKey, PairHash>;

class Solver {
public:
    Solver(const Model &l, const Model &r) : L_(l), R_(r) {}

    Tri solve() {
        constexpr unsigned kCap = 100000;
        for (unsigned round = 0; round < kCap; ++round) {
            for (auto &kv : table_)
                kv.second.seen = false;
            bool changed = false;
            Tri got = eval(L_.root, R_.root, changed);
            if (!changed)
                return got;
        }
        throw std::runtime_error("layout comparison did not converge");
    }

    std::vector<Witness> collect() {
        std::vector<Witness> out;
        PairSet visited;
        std::unordered_set<std::string> emitted;
        gather(L_.root, R_.root, "root", visited, out, emitted);
        if (out.empty()) { // defensive: every non-yes root must explain itself
            Tri t = triOf(L_.root, R_.root);
            if (t != Tri::yes)
                pushWitness("", L_.nodes[L_.root].die, R_.nodes[R_.root].die,
                            t == Tri::no ? "member-matching" : "unsupported",
                            "root", out, emitted);
        }
        return out;
    }

private:
    const Model &L_;
    const Model &R_;
    std::unordered_map<PairKey, Entry, PairHash> table_;

    static PairKey key(std::uint64_t l, std::uint64_t r) {
        return PairKey{l, r};
    }

    Tri triOf(std::uint64_t l, std::uint64_t r) const {
        auto it = table_.find(key(l, r));
        return it == table_.end() ? Tri::yes : it->second.tri;
    }

    // Member adjacency for aggregate matching. A hard edge needs equal bit
    // coordinates, equal width and a provably compatible target pair; a soft
    // edge additionally allows pairs that merely stay unknown. Multiplicity is
    // preserved: every member occurrence gets its own adjacency row/column.
    void edgesFor(std::uint64_t la, std::uint64_t ra,
                  std::vector<std::vector<unsigned>> &hard,
                  std::vector<std::vector<unsigned>> &soft,
                  bool &any_uncertain, bool &changed) {
        const Node &ln = L_.nodes[la];
        const Node &rn = R_.nodes[ra];
        hard.assign(ln.members.size(), {});
        soft.assign(ln.members.size(), {});
        any_uncertain = false;
        for (unsigned i = 0; i < ln.members.size(); ++i) {
            const Member &lm = ln.members[i];
            if (lm.place_unknown || lm.target_unknown)
                any_uncertain = true;
            for (unsigned j = 0; j < rn.members.size(); ++j) {
                const Member &rm = rn.members[j];
                if (rm.place_unknown || rm.target_unknown)
                    any_uncertain = true;
                bool same_place =
                    !lm.place_unknown && !rm.place_unknown &&
                    lm.place.bit_offset == rm.place.bit_offset &&
                    lm.place.bit_width == rm.place.bit_width;
                bool loose_place = lm.place_unknown || rm.place_unknown;
                if (!same_place && !loose_place)
                    continue;
                Tri t = eval(lm.target, rm.target, changed);
                if (t == Tri::no)
                    continue;
                if (same_place && t == Tri::yes)
                    hard[i].push_back(j);
                else
                    any_uncertain = true;
                soft[i].push_back(j);
            }
        }
    }

    // Kuhn maximum bipartite matching; adjacency order is declaration order,
    // which keeps every witness deterministic.
    static bool augment(unsigned i,
                        const std::vector<std::vector<unsigned>> &adj,
                        std::vector<int> &match_r,
                        std::vector<unsigned> &seen) {
        for (unsigned j : adj[i]) {
            if (seen[j])
                continue;
            seen[j] = 1;
            if (match_r[j] < 0 ||
                augment(static_cast<unsigned>(match_r[j]), adj, match_r,
                        seen)) {
                match_r[j] = static_cast<int>(i);
                return true;
            }
        }
        return false;
    }

    static bool perfectMatching(const std::vector<std::vector<unsigned>> &adj,
                                std::size_t right_count,
                                std::vector<int> &match_r) {
        match_r.assign(right_count, -1);
        std::vector<unsigned> seen(right_count, 0);
        for (unsigned i = 0; i < adj.size(); ++i) {
            std::fill(seen.begin(), seen.end(), 0);
            if (!augment(i, adj, match_r, seen))
                return false;
        }
        if (adj.size() != right_count)
            return false;
        return std::all_of(match_r.begin(), match_r.end(),
                           [](int v) { return v >= 0; });
    }

    Tri evalAggregate(std::uint64_t l, std::uint64_t r, bool &changed) {
        const Node &ln = L_.nodes[l];
        const Node &rn = R_.nodes[r];
        if (ln.agg != rn.agg)
            return Tri::no;
        // Evaluate every member pair first so the relation table covers the
        // whole reachable graph even when a size/matching failure below makes
        // the aggregate itself `no`; witness gathering relies on that coverage.
        std::vector<std::vector<unsigned>> hard, soft;
        bool uncertain = false;
        edgesFor(l, r, hard, soft, uncertain, changed);
        if (ln.byte_size != rn.byte_size)
            return Tri::no;
        std::vector<int> match;
        if (perfectMatching(hard, rn.members.size(), match))
            return Tri::yes;
        if (perfectMatching(soft, rn.members.size(), match))
            return Tri::unknown;
        return Tri::no;
    }

    Tri eval(std::uint64_t l, std::uint64_t r, bool &changed) {
        PairKey k = key(l, r);
        auto existing = table_.find(k);
        if (existing != table_.end() && existing->second.seen)
            return existing->second.tri;
        Tri assumed = Tri::yes;
        if (existing == table_.end())
            table_[k] = Entry{Tri::yes, true};
        else {
            assumed = existing->second.tri;
            existing->second.seen = true;
        }
        Tri result = computeLocal(l, r, changed);
        // Lattice order: yes > unknown > no.
        if (rank(result) < rank(assumed)) {
            table_[k].tri = result;
            changed = true;
        } else {
            table_[k].tri = assumed;
        }
        return table_[k].tri;
    }

    static unsigned rank(Tri t) {
        return t == Tri::yes ? 2 : t == Tri::unknown ? 1 : 0;
    }

    Tri computeLocal(std::uint64_t l, std::uint64_t r, bool &changed) {
        const Node &ln = L_.nodes[l];
        const Node &rn = R_.nodes[r];
        if (ln.kind == NodeKind::unknown || rn.kind == NodeKind::unknown)
            return Tri::unknown;
        if (ln.kind != rn.kind)
            return Tri::no;
        switch (ln.kind) {
        case NodeKind::base:
            if (ln.encoding != rn.encoding)
                return Tri::no;
            if (ln.byte_size != rn.byte_size)
                return Tri::no;
            return Tri::yes;
        case NodeKind::void_type:
            return Tri::yes;
        case NodeKind::pointer:
            if (ln.pointer_bytes != rn.pointer_bytes)
                return Tri::no;
            return eval(ln.pointee, rn.pointee, changed);
        case NodeKind::array:
            if (ln.dimension_count != rn.dimension_count ||
                ln.dimensions != rn.dimensions)
                return Tri::no;
            return eval(ln.element, rn.element, changed);
        case NodeKind::aggregate:
            return evalAggregate(l, r, changed);
        case NodeKind::unknown:
            return Tri::unknown;
        }
        return Tri::unknown;
    }

    static void pushWitness(const std::string &suffix, std::uint64_t ld,
                            std::uint64_t rd, const std::string &reason,
                            const std::string &prefix,
                            std::vector<Witness> &out,
                            std::unordered_set<std::string> &emitted) {
        std::string path = prefix + suffix;
        std::ostringstream tag;
        tag << path << '|' << ld << '|' << rd << '|' << reason;
        if (!emitted.insert(tag.str()).second)
            return;
        out.push_back(Witness{path, ld, rd, reason});
    }

    const char *leafReason(const Node &ln, const Node &rn) {
        if (ln.kind != rn.kind)
            return "kind";
        if (ln.kind == NodeKind::base)
            return ln.encoding != rn.encoding ? "encoding" : "size";
        if (ln.kind == NodeKind::pointer || ln.kind == NodeKind::array)
            return "size";
        if (ln.kind == NodeKind::aggregate)
            return ln.agg != rn.agg ? "kind" : "size";
        return "unsupported";
    }

    static std::string indexList(const std::vector<unsigned> &v) {
        std::ostringstream os;
        os << "{";
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (i)
                os << ",";
            os << v[i];
        }
        os << "}";
        return os.str();
    }

    bool isLeafConflict(const Node &ln, const Node &rn) {
        if (ln.kind != rn.kind)
            return true;
        switch (ln.kind) {
        case NodeKind::base:
            return ln.encoding != rn.encoding || ln.byte_size != rn.byte_size;
        case NodeKind::pointer:
            return ln.pointer_bytes != rn.pointer_bytes;
        case NodeKind::array:
            return ln.dimension_count != rn.dimension_count ||
                   ln.dimensions != rn.dimensions;
        case NodeKind::aggregate:
            return ln.agg != rn.agg || ln.byte_size != rn.byte_size;
        default:
            return false;
        }
    }

    void gather(std::uint64_t l, std::uint64_t r,
                const std::string &prefix,
                PairSet &visited,
                std::vector<Witness> &out,
                std::unordered_set<std::string> &emitted) {
        if (out.size() >= 64)
            return;
        if (!visited.insert(key(l, r)).second)
            return;
        Tri t = triOf(l, r);
        const Node &ln = L_.nodes[l];
        const Node &rn = R_.nodes[r];
        if (t == Tri::unknown) {
            // A generic unsupported witness only belongs to a pair where a node
            // itself is an unknown-type node. An aggregate/array/pointer that is
            // merely unknown because of a soft member/element edge gets its
            // concrete provenance from the descent below instead.
            if (ln.kind == NodeKind::unknown || rn.kind == NodeKind::unknown) {
                const Node &u = ln.kind == NodeKind::unknown ? ln : rn;
                pushWitness("", ln.die, rn.die,
                            "unsupported: " + u.unsupported_reason, prefix, out,
                            emitted);
            }
        } else if (t == Tri::no && isLeafConflict(ln, rn)) {
            // Record the leaf conflict, then keep descending so nested
            // unsupported or member-level provenance is not lost.
            pushWitness("", ln.die, rn.die, leafReason(ln, rn), prefix, out,
                        emitted);
        } else if (t == Tri::no && ln.kind == NodeKind::aggregate) {
            // No multiplicity-preserving bijection: report the aggregate with
            // both candidate index sets, never a fabricated pairing.
            std::vector<std::vector<unsigned>> hard, soft;
            bool uncertain = false, gather_changed = false;
            edgesFor(l, r, hard, soft, uncertain, gather_changed);
            std::vector<int> match;
            perfectMatching(soft, rn.members.size(), match);
            int unmatched = -1;
            std::vector<char> taken(ln.members.size(), 0);
            for (int li : match)
                if (li >= 0)
                    taken[li] = 1;
            for (unsigned i = 0; i < taken.size(); ++i)
                if (!taken[i]) {
                    unmatched = static_cast<int>(i);
                    break;
                }
            std::ostringstream reason;
            reason << "member-matching: no multiplicity-preserving bijection";
            std::uint64_t ld = ln.die, rd = rn.die;
            if (unmatched >= 0) {
                std::vector<unsigned> right_candidates;
                const Member &lm = ln.members[unmatched];
                for (unsigned j = 0; j < rn.members.size(); ++j) {
                    const Member &rm = rn.members[j];
                    if (lm.place_unknown || rm.place_unknown ||
                        (lm.place.bit_offset == rm.place.bit_offset &&
                         lm.place.bit_width == rm.place.bit_width))
                        right_candidates.push_back(j);
                }
                reason << "; left member index " << unmatched
                       << " candidates on right "
                       << indexList(right_candidates);
                // Provenance points at the unmatched member DIE itself.
                ld = lm.die;
                if (!right_candidates.empty())
                    rd = rn.members[right_candidates.front()].die;
            }
            pushWitness("", ld, rd, reason.str(), prefix, out,
                        emitted);
        }
        // Descend so the deep provenance behind every verdict stays reachable.
        switch (ln.kind) {
        case NodeKind::pointer:
            if (rn.kind == NodeKind::pointer)
                gather(ln.pointee, rn.pointee, prefix + "/pointer", visited,
                       out, emitted);
            break;
        case NodeKind::array:
            if (rn.kind == NodeKind::array)
                gather(ln.element, rn.element, prefix + "/array", visited,
                       out, emitted);
            break;
        case NodeKind::aggregate:
            if (rn.kind != NodeKind::aggregate)
                break;
            if (t == Tri::yes) {
                // Walk the actual multiplicity-preserving matching so only
                // adopted pairings contribute provenance.
                std::vector<std::vector<unsigned>> hard, soft;
                bool uncertain = false, gather_changed = false;
                edgesFor(l, r, hard, soft, uncertain, gather_changed);
                std::vector<int> match;
                if (!perfectMatching(hard, rn.members.size(), match))
                    break;
                for (unsigned j = 0; j < match.size(); ++j) {
                    if (match[j] < 0)
                        continue;
                    unsigned i = static_cast<unsigned>(match[j]);
                    const Member &lm = ln.members[i];
                    std::ostringstream seg;
                    seg << "/member[" << lm.decl_index << "->"
                        << rn.members[j].decl_index << "]";
                    gather(lm.target, rn.members[j].target,
                           prefix + seg.str(), visited, out, emitted);
                }
            } else {
                // Not a proved-yes aggregate: walk every candidate pair,
                // including members whose place/target is uncertain, so the
                // unsupported provenance behind an indeterminate edge stays
                // reachable even when the aggregate itself is already `no`.
                for (unsigned i = 0; i < ln.members.size(); ++i) {
                    const Member &lm = ln.members[i];
                    for (unsigned j = 0; j < rn.members.size(); ++j) {
                        const Member &rm = rn.members[j];
                        bool reachable =
                            lm.place_unknown || rm.place_unknown ||
                            (lm.place.bit_offset == rm.place.bit_offset &&
                             lm.place.bit_width == rm.place.bit_width);
                        if (!reachable)
                            continue;
                        std::ostringstream seg;
                        seg << "/member[" << lm.decl_index << "->"
                            << rm.decl_index << "]";
                        std::string here = prefix + seg.str();
                        if (lm.place_unknown || rm.place_unknown) {
                            const std::string &why =
                                lm.place_unknown ? lm.soft_reason
                                                 : rm.soft_reason;
                            pushWitness("", lm.die, rm.die,
                                        "unsupported: " +
                                            (why.empty() ? "member position"
                                                         : why),
                                        here, out, emitted);
                        }
                        gather(lm.target, rm.target, here, visited, out,
                               emitted);
                    }
                }
            }
            break;
        default:
            break;
        }
    }
};

} // namespace

Comparison compare(const std::string &left_elf, std::uint64_t left_info_die,
                   const std::string &right_elf, std::uint64_t right_info_die) {
    // Each query owns its readers and tables; a thrown failure leaves no state
    // behind, so the next comparison starts clean.
    ObjectReader lr(left_elf, static_cast<Dwarf_Off>(left_info_die));
    ObjectReader rr(right_elf, static_cast<Dwarf_Off>(right_info_die));
    Model lm = lr.read();
    Model rm = rr.read();
    Solver solver(lm, rm);
    Tri tri = solver.solve();
    Comparison c;
    c.verdict = tri == Tri::yes ? Verdict::compatible
                                : tri == Tri::no ? Verdict::incompatible
                                                 : Verdict::indeterminate;
    c.witnesses = solver.collect();
    return c;
}

} // namespace dwarf_layout
