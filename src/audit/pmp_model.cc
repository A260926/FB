// PMP state model: interval geometry, access checks and S-mode span maps.
// The model is offline: it only inspects State values supplied by the caller.
#include "pmp_internal.h"
#include <algorithm>
#include <stdexcept>
namespace rv8audit {
namespace {
constexpr uint8_t kL = 0x80, kA = 0x18, kX = 4, kW = 2, kR = 1;

bool valid_cfg_byte(uint8_t c) {
	if (c & 0x60) return false;            // reserved zero bits
	if ((c & (kW | kR)) == kW) return false; // W=1,R=0 is reserved
	return true;
}
}

void validate_state(const State& st) {
	if (st.x[0] != 0) throw std::invalid_argument("x0 must be zero");
	for (uint32_t a : st.addr)
		if (a & ~kAddrMask) throw std::invalid_argument("pmpaddr exceeds 30 bits");
	for (uint8_t c : st.cfg)
		if (!valid_cfg_byte(c)) throw std::invalid_argument("reserved pmpcfg bits");
	if (st.mstatus & ~kMstatusMask) throw std::invalid_argument("mstatus reserved bits");
	if (((st.mstatus >> 11) & 3) == 2) throw std::invalid_argument("MPP=2 reserved");
}

void validate_ranges(const std::vector<Range>& ranges) {
	for (const Range& r : ranges) {
		if (r.lo > kPhysTop || r.hi > kPhysTop || r.lo >= r.hi)
			throw std::invalid_argument("bad protection range");
	}
	for (size_t i = 0; i < ranges.size(); ++i)
		for (size_t j = i + 1; j < ranges.size(); ++j) {
			const Range &a = ranges[i], &b = ranges[j];
			if (a.lo < b.hi && b.lo < a.hi)
				throw std::invalid_argument("protection ranges overlap");
		}
}

std::vector<Range> normalize_ranges(const std::vector<Range>& ranges) {
	std::vector<Range> out = ranges;
	std::sort(out.begin(), out.end(), [](const Range& a, const Range& b) {
		return a.lo < b.lo;
	});
	std::vector<Range> merged;
	for (const Range& r : out) {
		if (!merged.empty() && merged.back().hi >= r.lo)
			merged.back().hi = std::max(merged.back().hi, r.hi);
		else
			merged.push_back(r);
	}
	return merged;
}

bool entry_cover(const State& st, int i, Cover& out) {
	const uint8_t mode = (st.cfg[i] & kA) >> 3;
	const uint64_t a = st.addr[i];
	switch (mode) {
	case 0: // OFF
		return false;
	case 1: { // TOR
		const uint64_t lo = i == 0 ? 0 : uint64_t(st.addr[i - 1]) * 4;
		const uint64_t hi = a * 4;
		if (lo >= hi) return false;
		out = {lo, hi};
		return true;
	}
	case 2: // NA4
		out = {a * 4, a * 4 + 4};
		return true;
	default: { // NAPOT
		uint32_t v = uint32_t(a);
		int ones = 0;
		while (ones < 30 && (v & 1u)) { ++ones; v >>= 1; }
		const uint64_t order = uint64_t(ones) + 3; // 2^(ones+3) bytes
		const uint64_t size = uint64_t(1) << order;
		// Strip the ones plus the single zero separator bit before realigning.
		const uint64_t base = (a >> (ones + 1)) << order;
		out = {base, std::min(kPhysTop, base + size)};
		return out.lo < out.hi;
	}
	}
}

Decision Check(const State& st, const Query& q) {
	validate_state(st);
	if (q.size == 0 || q.address > kPhysTop || q.address + q.size > kPhysTop)
		throw std::invalid_argument("bad query interval");
	const unsigned bits = static_cast<unsigned>(q.access);
	if (bits == 0 || (bits & (bits - 1)) != 0)
		throw std::invalid_argument("query needs exactly one access bit");
	if (q.privilege != Priv::U && q.privilege != Priv::S && q.privilege != Priv::M)
		throw std::invalid_argument("bad privilege");

	const uint64_t lo = q.address, hi = q.address + q.size;
	int winner = -1;
	Cover cover{};
	for (int i = 0; i < 16; ++i) {
		Cover c;
		if (entry_cover(st, i, c) && c.lo < hi && lo < c.hi) {
			winner = i;
			cover = c;
			break;
		}
	}

	Priv effective = q.privilege;
	if (q.privilege == Priv::M && (st.mstatus & kMprvBit) &&
	    q.access != Access::Execute)
		effective = static_cast<Priv>((st.mstatus >> 11) & 3);

	if (winner < 0) {
		const bool allow = effective == Priv::M;
		return {allow, -1, allow ? Reason::Allow : Reason::NoMatch, effective};
	}
	if (!(cover.lo <= lo && hi <= cover.hi))
		return {false, winner, Reason::Partial, effective};

	const bool locked = (st.cfg[winner] & kL) != 0;
	if (effective == Priv::M && !locked)
		return {true, winner, Reason::Allow, effective};

	const uint8_t perm = st.cfg[winner] & (kR | kW | kX);
	const bool allow =
	    (q.access == Access::Read && (perm & kR)) ||
	    (q.access == Access::Write && (perm & kW)) ||
	    (q.access == Access::Execute && (perm & kX));
	return {allow, winner, allow ? Reason::Allow : Reason::Permission, effective};
}

std::vector<Span> Map(const State& st, const std::vector<Range>& ranges) {
	validate_state(st);
	validate_ranges(ranges);
	struct Cell { uint64_t lo, hi; uint8_t perm; int winner; };
	std::vector<Cell> cells;
	for (const Range& r : normalize_ranges(ranges)) {
		uint64_t pos = r.lo;
		while (pos < r.hi) {
			int winner = -1;
			Cover cover{};
			for (int i = 0; i < 16; ++i) {
				Cover c;
				if (entry_cover(st, i, c) && c.lo <= pos && pos < c.hi) {
					winner = i;
					cover = c;
					break;
				}
			}
			uint64_t next = r.hi;
			uint8_t perm = 0;
			if (winner >= 0) {
				next = std::min(next, cover.hi);
				perm = st.cfg[winner] & (kR | kW | kX);
			}
			// The next entry boundary can also end this span early.
			for (int i = 0; i < 16; ++i) {
				Cover c;
				if (entry_cover(st, i, c) && c.lo > pos && c.lo < next)
					next = c.lo;
			}
			if (!cells.empty() && cells.back().hi == pos &&
			    cells.back().perm == perm && cells.back().winner == winner)
				cells.back().hi = next;
			else
				cells.push_back({pos, next, perm, winner});
			pos = next;
		}
	}
	std::vector<Span> spans;
	spans.reserve(cells.size());
	for (const Cell& c : cells)
		spans.push_back({c.lo, c.hi, c.perm, c.winner});
	return spans;
}
}
