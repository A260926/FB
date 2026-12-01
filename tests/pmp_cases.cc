// Hand-computed PMP audit cases. Instruction words are encoded directly from
// the RV32I bit layout (not via the production encoder), and every expected
// number is calculated by hand in the comment above the case.
#include "task_support/check.h"
#include "src/audit/pmp.h"
#include <cstdint>
#include <functional>
#include <vector>
using namespace rv8audit;

namespace {

void push_word(std::vector<uint8_t>& code, uint32_t w) {
	code.push_back(uint8_t(w));
	code.push_back(uint8_t(w >> 8));
	code.push_back(uint8_t(w >> 16));
	code.push_back(uint8_t(w >> 24));
}
uint32_t lui(unsigned rd, uint32_t imm20) { // imm20 is the upper-20 field
	return (imm20 << 12) | (rd << 7) | 0x37u;
}
uint32_t itype(unsigned f3, unsigned rd, unsigned rs1, int imm,
               uint32_t op = 0x13u) {
	return ((uint32_t(imm) & 0xfffu) << 20) | (uint32_t(rs1) << 15) |
	       (uint32_t(f3) << 12) | (uint32_t(rd) << 7) | op;
}
uint32_t addi(unsigned rd, unsigned rs1, int imm) { return itype(0, rd, rs1, imm); }
uint32_t andi(unsigned rd, unsigned rs1, int imm) { return itype(7, rd, rs1, imm); }
uint32_t ori(unsigned rd, unsigned rs1, int imm) { return itype(6, rd, rs1, imm); }
uint32_t slli(unsigned rd, unsigned rs1, unsigned sh) { return itype(1, rd, rs1, int(sh)); }
uint32_t csr(unsigned f3, unsigned rd, unsigned csr, unsigned src) {
	return (uint32_t(csr) << 20) | (uint32_t(src) << 15) | (uint32_t(f3) << 12) |
	       (uint32_t(rd) << 7) | 0x73u;
}
uint32_t csrrw(unsigned rd, unsigned c, unsigned rs1) { return csr(1, rd, c, rs1); }
uint32_t csrrs(unsigned rd, unsigned c, unsigned rs1) { return csr(2, rd, c, rs1); }
uint32_t csrrc(unsigned rd, unsigned c, unsigned rs1) { return csr(3, rd, c, rs1); }
uint32_t csrrwi(unsigned rd, unsigned c, unsigned z) { return csr(5, rd, c, z); }
uint32_t csrrsi(unsigned rd, unsigned c, unsigned z) { return csr(6, rd, c, z); }
uint32_t csrrci(unsigned rd, unsigned c, unsigned z) { return csr(7, rd, c, z); }

bool throws_invalid(const std::function<void()>& f) {
	try { f(); } catch (const std::invalid_argument&) { return true; } catch (...) { return false; }
	return false;
}

// ---------------- csr group ----------------

// addi x5,x0,0x403 ; csrrw x0,pmpaddr0,x5 : plain write, before/requested/after.
int csr_basic_write() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 0x403));
	push_word(code, csrrw(0, 0x3b0, 5));
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 1);
	const CsrEvent& e = r.events[0];
	TASK_CHECK(e.offset == 4 && e.csr == 0x3b0 && e.write_attempt);
	TASK_CHECK(e.before == 0 && e.requested == 0x403 && e.after == 0x403);
	TASK_CHECK(e.locked_mask == 0 && r.final.addr[0] == 0x403);
	TASK_CHECK(st.addr[0] == 0); // input untouched
	return 0;
}

// csrrw x6,pmpaddr1,x6 with x6=0x55: source read first, old value (0) wins in rd.
int csr_rd_equals_rs1() {
	std::vector<uint8_t> code;
	push_word(code, csrrw(6, 0x3b1, 6));
	State st; st.x[6] = 0x55;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 1);
	TASK_CHECK(r.events[0].before == 0 && r.events[0].after == 0x55);
	TASK_CHECK(r.final.addr[1] == 0x55 && r.final.x[6] == 0);
	TASK_CHECK(st.x[6] == 0x55);
	return 0;
}

// csrrs x7,pmpcfg0,x0 and csrrsi x0,pmpcfg0,0: register/immediate zero suppresses.
int csr_zero_source_suppress() {
	std::vector<uint8_t> code;
	push_word(code, csrrs(7, 0x3a0, 0));
	push_word(code, csrrsi(0, 0x3a0, 0));
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 2);
	TASK_CHECK(!r.events[0].write_attempt && !r.events[1].write_attempt);
	TASK_CHECK(r.events[0].requested == 0 && r.events[0].after == 0);
	TASK_CHECK(r.events[1].requested == 0 && r.events[1].after == 0);
	TASK_CHECK(r.final.x[7] == 0); // pure read returns old value zero
	return 0;
}

// csrrs with nonzero rs1 holding zero still attempts a write.
int csr_nonzero_reg_zero_value() {
	std::vector<uint8_t> code;
	push_word(code, csrrs(9, 0x3a0, 8)); // x8 = 0
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 1);
	TASK_CHECK(r.events[0].write_attempt);
	TASK_CHECK(r.events[0].requested == 0 && r.events[0].after == 0);
	return 0;
}

// set 0x1f then clear W (bit 1): requested values are the raw RMW results.
int csr_set_clear_and_mask() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 0x1f));
	push_word(code, csrrw(0, 0x3a0, 5));   // pmpcfg0 <- 0x0000001f
	push_word(code, csrrci(0, 0x3a0, 2));  // clear bit 1 -> 0x1d
	push_word(code, csrrsi(0, 0x3a0, 2));  // set bit 1   -> 0x1f
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 3);
	TASK_CHECK(r.events[0].after == 0x1f);
	TASK_CHECK(r.events[1].before == 0x1f && r.events[1].requested == 0x1d &&
	           r.events[1].after == 0x1d);
	TASK_CHECK(r.events[2].requested == 0x1f && r.events[2].after == 0x1f);
	return 0;
}

// pmpaddr stores only low 30 bits: 0xfffff000 -> 0x3ffff000.
int csr_addr_masking() {
	std::vector<uint8_t> code;
	push_word(code, lui(5, 0xfffff));          // x5 = 0xfffff000
	push_word(code, csrrw(0, 0x3b2, 5));       // pmpaddr2
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete);
	TASK_CHECK(r.events[0].requested == 0xfffff000u);
	TASK_CHECK(r.events[0].after == 0x3ffff000u);
	TASK_CHECK(r.final.addr[2] == 0x3ffff000u);
	return 0;
}

// mstatus keeps only MPRV (bit17) and MPP (bits12:11); MPRV=1,MPP=1 -> 0x20800.
int csr_mstatus_rwm() {
	std::vector<uint8_t> code;
	push_word(code, lui(5, 0x21));                  // x5 = 0x21000
	push_word(code, addi(5, 5, 0x800));             // 0x21000 - 0x800 = 0x20800
	push_word(code, csrrw(0, 0x300, 5));            // mstatus <- masked x5
	push_word(code, addi(7, 0, 0x7ff));             // x7 = 0x7ff
	push_word(code, csrrs(6, 0x300, 7));            // set low bits, read old into x6
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 2);
	TASK_CHECK(r.events[0].requested == 0x00020800u);
	TASK_CHECK(r.events[0].after == 0x00020800u);
	TASK_CHECK(r.events[1].before == 0x00020800u);
	TASK_CHECK(r.events[1].requested == 0x00020fffu); // raw RMW keeps garbage
	TASK_CHECK(r.events[1].after == 0x00020800u);
	TASK_CHECK(r.final.x[6] == 0x00020800u);
	return 0;
}

// All six CSR opcodes in one straight-line sequence, including immediate and
// register clear/write forms and a suppressed trailing read.
int csr_six_ops_coverage() {
	std::vector<uint8_t> code;
	State seed; seed.x[5] = 0x10;
	push_word(code, csrrwi(0, 0x3a0, 0x1f)); // cfg0 <- 0x1f (NAPOT+RWX)
	push_word(code, csrrc(6, 0x3a0, 5));     // clear x5=0x10 -> 0x0f (OFF+RWX), old into x6
	push_word(code, csrrs(0, 0x3a0, 5));     // set 0x10 -> 0x1f
	push_word(code, csrrci(0, 0x3a0, 0x10)); // clear A bits -> 0x0f
	push_word(code, csrrsi(0, 0x3a0, 0x10)); // set A bits -> 0x1f
	push_word(code, csrrsi(7, 0x3a0, 0));    // suppressed read, old value into x7
	auto r = Analyze(code, seed, {});
	TASK_CHECK(r.complete && r.events.size() == 6);
	const bool attempt[] = {true, true, true, true, true, false};
	for (int i = 0; i < 6; ++i) TASK_CHECK(r.events[i].write_attempt == attempt[i]);
	TASK_CHECK(r.events[1].before == 0x1f && r.events[1].requested == 0x0f &&
	           r.events[1].after == 0x0f);
	TASK_CHECK(r.final.cfg[0] == 0x1f && r.final.x[6] == 0x1f && r.final.x[7] == 0x1f);
	return 0;
}

// arithmetic: LUI/ADDI wrap, ANDI/ORI/SLLI, x0 hard-wired, FENCE no-op.
int csr_gpr_arith_and_fence() {
	std::vector<uint8_t> code;
	push_word(code, lui(5, 0xfffff));       // 0xfffff000
	push_word(code, addi(5, 5, 0x7ff));     // wraps to 0xfffff7ff
	push_word(code, ori(5, 5, 0x080));      // 0xfffff7ff | 0x80 = 0xfffff7ff
	push_word(code, andi(5, 5, 0x07f));     // 0x7f
	push_word(code, slli(5, 5, 4));         // 0x7f0
	push_word(code, addi(0, 5, 1));         // x0 stays zero
	push_word(code, 0x0000000fu);           // fence (MISC-MEM, funct3=0)
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.empty());
	TASK_CHECK(r.final.x[5] == 0x7f0 && r.final.x[0] == 0);
	TASK_CHECK(r.stop_offset == code.size());
	return 0;
}

// ---------------- locks group ----------------

// Locked cfg byte keeps every bit; other bytes of the same CSR still update.
int locks_cfg_byte_preserved() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 0x1f));          // x5 = 0x1f
	push_word(code, slli(5, 5, 8));             // x5 = 0x1f00
	push_word(code, csrrw(0, 0x3a0, 5));        // byte1 <- 0x1f, byte0 stays locked
	State st; st.cfg[0] = 0x9f;                 // L+TOR+RWX locked
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 1);
	TASK_CHECK(r.events[0].requested == 0x00001f00u);
	TASK_CHECK(r.events[0].after == 0x00001f9fu);
	TASK_CHECK(r.events[0].locked_mask == 0xffu);
	TASK_CHECK(r.final.cfg[0] == 0x9f && r.final.cfg[1] == 0x1f);
	return 0;
}

// Own locked pmpaddr is frozen; locked_mask covers all 30 bits even on no change.
int locks_own_addr_frozen() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 0x123));
	push_word(code, csrrw(0, 0x3b0, 5));
	State st; st.cfg[0] = 0x99; st.addr[0] = 0x42;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 1);
	TASK_CHECK(r.events[0].locked_mask == 0x3fffffffu);
	TASK_CHECK(r.events[0].after == 0x42 && r.final.addr[0] == 0x42);
	return 0;
}

// Locked TOR entry 1 freezes addr0 even though entry0 is OFF and unlocked.
int locks_tor_successor_freezes_prev() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 0x111));
	push_word(code, csrrw(0, 0x3b0, 5)); // addr0: frozen
	push_word(code, csrrw(0, 0x3b1, 5)); // addr1: own lock
	push_word(code, csrrw(0, 0x3b2, 5)); // addr2: free
	State st;
	st.cfg[0] = 0x00;                 // OFF, unlocked
	st.cfg[1] = 0x88;                 // L + TOR, no permissions
	st.addr[0] = 0x100; st.addr[1] = 0x200;
	auto r = Analyze(code, st, {});
	TASK_CHECK(r.complete && r.events.size() == 3);
	TASK_CHECK(r.events[0].locked_mask == 0x3fffffffu && r.final.addr[0] == 0x100);
	TASK_CHECK(r.events[1].locked_mask == 0x3fffffffu && r.final.addr[1] == 0x200);
	TASK_CHECK(r.events[2].locked_mask == 0 && r.final.addr[2] == 0x111);
	return 0;
}

// Ignored writes and pure reads against a locked entry still append events.
int locks_unchanged_steps_retained() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 1));
	push_word(code, csrrw(0, 0x3a0, 5)); // ignored: byte0 locked
	push_word(code, csrrs(6, 0x3a0, 0));  // pure read
	State st; st.cfg[0] = 0x9f;
	auto r = Analyze(code, st, {{0x1000, 0x1010}});
	TASK_CHECK(r.complete && r.events.size() == 2);
	TASK_CHECK(r.events[0].after == 0x9f && r.events[1].after == 0x9f);
	TASK_CHECK(r.events[0].spans.size() == r.events[1].spans.size());
	for (size_t i = 0; i < r.events[0].spans.size(); ++i) {
		const Span &a = r.events[0].spans[i], &b = r.events[1].spans[i];
		TASK_CHECK(a.lo == b.lo && a.hi == b.hi && a.permissions == b.permissions &&
		           a.winner == b.winner);
	}
	TASK_CHECK(r.final.x[6] == 0x9f);
	return 0;
}

// ---------------- priority group ----------------

// Lowest intersecting entry wins; partial coverage cannot fall through to entry1.
int priority_partial_denies_no_stitch() {
	State st;
	// entry0 NAPOT 0x403 -> [0x1000,0x1020), R+W (its addr is reused as entry1's TOR base)
	st.addr[0] = 0x403; st.cfg[0] = 0x1b;
	// entry1 TOR [0x100c,0x1030), RWX
	st.addr[1] = 0x40c; st.cfg[1] = 0x0f;
	auto inside = Check(st, {0x1010, 8, Priv::S, Access::Read});
	TASK_CHECK(inside.allowed && inside.winner == 0 && inside.reason == Reason::Allow);
	auto crossing = Check(st, {0x101c, 8, Priv::S, Access::Execute});
	TASK_CHECK(!crossing.allowed && crossing.winner == 0 &&
	           crossing.reason == Reason::Partial);
	// Two adjacent locked TOR entries R-only; entry0 stays OFF as the shared base.
	State st2;
	st2.addr[0] = 0x400;                 // base 0x1000
	st2.addr[1] = 0x404; st2.addr[2] = 0x408; // entry1 [0x1000,0x1010), entry2 [0x1010,0x1020)
	st2.cfg[1] = 0x89; st2.cfg[2] = 0x89;
	auto seam = Check(st2, {0x100c, 8, Priv::S, Access::Read});
	TASK_CHECK(!seam.allowed && seam.winner == 1 && seam.reason == Reason::Partial);
	return 0;
}

// No match: M allowed, S/U denied, winner -1.
int priority_no_match_modes() {
	State st;
	auto m = Check(st, {0x2000, 4, Priv::M, Access::Write});
	auto s = Check(st, {0x2000, 4, Priv::S, Access::Write});
	auto u = Check(st, {0x2000, 4, Priv::U, Access::Read});
	TASK_CHECK(m.allowed && m.winner == -1 && m.reason == Reason::Allow);
	TASK_CHECK(!s.allowed && s.winner == -1 && s.reason == Reason::NoMatch);
	TASK_CHECK(!u.allowed && u.reason == Reason::NoMatch);
	return 0;
}

// Unlocked match bypasses R/W/X for M; a locked match enforces permissions.
int priority_m_bypass_vs_locked() {
	State st;
	st.addr[0] = 0x400; st.cfg[0] = 0x19; // NA4 [0x1000,0x1004), R only, unlocked
	auto unlocked = Check(st, {0x1000, 4, Priv::M, Access::Write});
	TASK_CHECK(unlocked.allowed && unlocked.winner == 0);
	st.cfg[0] = 0x99; // same region, locked R only
	auto locked = Check(st, {0x1000, 4, Priv::M, Access::Write});
	TASK_CHECK(!locked.allowed && locked.reason == Reason::Permission);
	auto lockok = Check(st, {0x1000, 4, Priv::M, Access::Read});
	TASK_CHECK(lockok.allowed && lockok.reason == Reason::Allow);
	return 0;
}

// MPRV redirects M data accesses to MPP=U; instruction fetch stays M.
int priority_mprv_data_vs_fetch() {
	State st;
	st.addr[0] = 0x403; st.cfg[0] = 0x19; // NAPOT [0x1000,0x1020) R only, unlocked
	st.mstatus = (1u << 17); // MPRV=1, MPP=U
	auto data_r = Check(st, {0x1000, 4, Priv::M, Access::Read});
	auto data_w = Check(st, {0x1000, 4, Priv::M, Access::Write});
	auto fetch = Check(st, {0x1000, 4, Priv::M, Access::Execute});
	TASK_CHECK(data_r.allowed && data_r.effective == Priv::U);
	TASK_CHECK(!data_w.allowed && data_w.effective == Priv::U &&
	           data_w.reason == Reason::Permission);
	TASK_CHECK(fetch.allowed && fetch.effective == Priv::M);
	// MPP=S changes only the effective data mode.
	st.mstatus = (1u << 17) | (1u << 11);
	auto data_s = Check(st, {0x1000, 4, Priv::M, Access::Write});
	TASK_CHECK(!data_s.allowed && data_s.effective == Priv::S);
	return 0;
}

// Fully matched permission denial reports Permission with the winning entry.
int priority_permission_reason() {
	State st;
	st.addr[0] = 0x403; st.cfg[0] = 0x9b; // locked NAPOT, R+W, no X
	auto d = Check(st, {0x1010, 4, Priv::S, Access::Execute});
	TASK_CHECK(!d.allowed && d.winner == 0 && d.reason == Reason::Permission);
	return 0;
}

// ---------------- timeline group ----------------

// Open RWX then drop W: the W+X window exists only at the middle snapshot.
int timeline_open_then_tighten() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 0x403));       // 0: addr value
	push_word(code, addi(6, 0, 0x1f));        // 4: RWX cfg
	push_word(code, csrrw(0, 0x3b0, 5));      // 8: pmpaddr0
	push_word(code, csrrw(0, 0x3a0, 6));      // 12: cfg RWX
	push_word(code, addi(6, 0, 0x1d));        // 16: RX cfg
	push_word(code, csrrw(0, 0x3a0, 6));      // 20: cfg tightens
	State st;
	auto r = Analyze(code, st, {{0x1000, 0x1020}});
	TASK_CHECK(r.complete && r.events.size() == 3);
	TASK_CHECK(r.events[0].offset == 8 && r.events[1].offset == 12 &&
	           r.events[2].offset == 20);
	TASK_CHECK(r.initial_spans.size() == 1 && r.initial_spans[0].permissions == 0 &&
	           r.initial_spans[0].winner == -1);
	TASK_CHECK(r.events[0].spans[0].permissions == 0); // cfg still OFF
	const Span& open = r.events[1].spans[0];
	TASK_CHECK(open.lo == 0x1000 && open.hi == 0x1020 && open.permissions == 7 &&
	           open.winner == 0);
	const Span& tight = r.events[2].spans[0];
	TASK_CHECK(tight.permissions == 5 && (tight.permissions & 2) == 0);
	// Snapshot is a copy: later mutation does not rewrite history.
	TASK_CHECK(r.events[1].spans[0].permissions == 7);
	return 0;
}

// Inverted TOR (lower >= upper) matches nothing at all.
int timeline_inverted_tor() {
	State st;
	st.addr[0] = 0x200; // lower = 0x800
	st.addr[1] = 0x100; // upper = 0x400
	st.cfg[1] = 0x09;   // TOR + R
	auto d = Check(st, {0x500, 4, Priv::S, Access::Read});
	TASK_CHECK(!d.allowed && d.winner == -1 && d.reason == Reason::NoMatch);
	auto spans = Map(st, {{0x400, 0x800}});
	TASK_CHECK(spans.size() == 1 && spans[0].permissions == 0 &&
	           spans[0].winner == -1 && spans[0].lo == 0x400 &&
	           spans[0].hi == 0x800);
	return 0;
}

// Max NAPOT: addr 0x3fffffff (30 ones) covers the whole 4 GiB domain, clipped.
int timeline_max_napot() {
	State st;
	st.addr[15] = 0x3fffffffu;
	st.cfg[15] = 0x1b; // NAPOT R+W
	auto d = Check(st, {0xfffffff0u, 16, Priv::S, Access::Read});
	TASK_CHECK(d.allowed && d.winner == 15 && d.reason == Reason::Allow);
	auto spans = Map(st, {{0x1000, 0x1020}});
	TASK_CHECK(spans.size() == 1 && spans[0].winner == 15 &&
	           spans[0].permissions == 3 && spans[0].lo == 0x1000 &&
	           spans[0].hi == 0x1020);
	return 0;
}

// NA4 is exactly four bytes and rejects a misaligned/overrunning access.
int timeline_na4_geometry() {
	State st;
	st.addr[3] = 0x400; // byte 0x1000
	st.cfg[3] = 0x11;   // NA4 + R
	auto ok = Check(st, {0x1000, 4, Priv::S, Access::Read});
	auto bad = Check(st, {0x1001, 4, Priv::S, Access::Read});
	TASK_CHECK(ok.allowed && ok.winner == 3);
	TASK_CHECK(!bad.allowed && bad.winner == 3 && bad.reason == Reason::Partial);
	return 0;
}

// Gaps between protection ranges are not filled and equal-perm spans from the
// same entry stay separate across the gap.
int timeline_sparse_ranges_and_merge() {
	State st;
	st.addr[0] = 0x403; st.cfg[0] = 0x1b; // NAPOT [0x1000,0x1020) RW
	auto spans = Map(st, {{0x1000, 0x1008}, {0x1018, 0x1020}});
	TASK_CHECK(spans.size() == 2);
	TASK_CHECK(spans[0].lo == 0x1000 && spans[0].hi == 0x1008);
	TASK_CHECK(spans[1].lo == 0x1018 && spans[1].hi == 0x1020);
	// Adjacent cells with different winners never merge.
	State st2;
	st2.addr[0] = 0x402; st2.addr[1] = 0x404; // TOR halves of [0x1000,0x1010)
	st2.cfg[0] = 0x8b; st2.cfg[1] = 0x8b;     // same perms, different entry
	auto s2 = Map(st2, {{0x1000, 0x1010}});
	TASK_CHECK(s2.size() == 2 && s2[0].winner == 0 && s2[1].winner == 1);
	return 0;
}

// ---------------- errors group ----------------

// Truncated final word: stop at the partial offset with the full prefix kept.
int errors_truncated() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 1));
	push_word(code, csrrw(0, 0x3b0, 5));
	code.push_back(0x13); code.push_back(0x00); // two dangling bytes
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "length");
	TASK_CHECK(r.stop_offset == 8 && r.events.size() == 1);
	TASK_CHECK(r.final.addr[0] == 1);
	return 0;
}

// Compressed encoding (low bits != 11) stops with 'length'.
int errors_compressed() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 1));
	code.push_back(0x01); code.push_back(0x00); // c.addi-like halfword
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "length" && r.stop_offset == 4);
	TASK_CHECK(r.events.empty());
	return 0;
}

// Illegal 32-bit word (SYSTEM funct3=4 is an unallocated slot) -> 'decode'.
int errors_illegal_decode() {
	std::vector<uint8_t> code;
	push_word(code, 0x00004073u);
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "decode" && r.stop_offset == 0);
	return 0;
}

// Legal decode but unsupported opcode (R-type add / branch) -> 'unsupported'.
int errors_unsupported_op() {
	std::vector<uint8_t> code;
	push_word(code, 0x003102b3u); // add x5,x2,x3
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "unsupported" && r.stop_offset == 0);
	std::vector<uint8_t> code2;
	push_word(code2, 0x00000063u); // beq x0,x0,0
	auto r2 = Analyze(code2, st, {});
	TASK_CHECK(!r2.complete && r2.diagnostic == "unsupported");
	return 0;
}

// CSR outside the modelled set -> 'csr'.
int errors_unknown_csr() {
	std::vector<uint8_t> code;
	push_word(code, csrrw(0, 0x340, 0)); // mscratch
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "csr" && r.stop_offset == 0);
	TASK_CHECK(r.events.empty());
	return 0;
}

// W=1,R=0 cfg byte is reserved: no event, nothing commits.
int errors_reserved_cfg() {
	std::vector<uint8_t> code;
	push_word(code, addi(5, 0, 2));    // W only
	push_word(code, csrrw(0, 0x3a0, 5));
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "reserved");
	TASK_CHECK(r.stop_offset == 4 && r.events.empty());
	TASK_CHECK(r.final.cfg[0] == 0);
	// Reserved zero bits 0x60 are rejected as well.
	std::vector<uint8_t> code2;
	push_word(code2, addi(5, 0, 0x60));
	push_word(code2, csrrw(0, 0x3a0, 5));
	auto r2 = Analyze(code2, st, {});
	TASK_CHECK(!r2.complete && r2.diagnostic == "reserved");
	return 0;
}

// mstatus MPP=2 is reserved after masking; the instruction commits nothing.
int errors_reserved_mpp() {
	std::vector<uint8_t> code;
	push_word(code, lui(5, 0x1));             // x5 = 0x1000 -> MPP field = 0b10
	push_word(code, csrrw(0, 0x300, 5));
	State st;
	auto r = Analyze(code, st, {});
	TASK_CHECK(!r.complete && r.diagnostic == "reserved");
	TASK_CHECK(r.events.empty() && r.final.mstatus == 0);
	return 0;
}

// A failing run leaves no residue: a fresh Analyze call on the same inputs and
// an untouched State still produces the full result.
int errors_no_state_leakage() {
	State st; st.x[5] = 7;
	std::vector<uint8_t> bad;
	push_word(bad, 0x00004073u);
	auto rb = Analyze(bad, st, {});
	TASK_CHECK(!rb.complete);
	std::vector<uint8_t> good;
	push_word(good, csrrw(0, 0x3b0, 5));
	auto rg = Analyze(good, st, {});
	TASK_CHECK(rg.complete && rg.events.size() == 1 && rg.final.addr[0] == 7);
	TASK_CHECK(st.x[5] == 7 && st.addr[0] == 0);
	return 0;
}

// Invalid caller inputs throw std::invalid_argument.
int errors_input_validation() {
	TASK_CHECK(throws_invalid([] { State s; s.cfg[0] = 0x60; Check(s, {0, 4, Priv::S, Access::Read}); }));
	TASK_CHECK(throws_invalid([] { State s; s.cfg[0] = 2; Check(s, {0, 4, Priv::S, Access::Read}); }));
	TASK_CHECK(throws_invalid([] { State s; s.addr[0] = 0x40000000u; Check(s, {0, 4, Priv::S, Access::Read}); }));
	TASK_CHECK(throws_invalid([] { State s; s.mstatus = 1u << 12; Check(s, {0, 4, Priv::S, Access::Read}); }));
	TASK_CHECK(throws_invalid([] { State s; s.x[0] = 1; Check(s, {0, 4, Priv::S, Access::Read}); }));
	TASK_CHECK(throws_invalid([] { State s; Check(s, {0, 0, Priv::S, Access::Read}); }));
	TASK_CHECK(throws_invalid([] { State s; Check(s, {0x1000, 4, Priv::S, static_cast<Access>(7)}); }));
	TASK_CHECK(throws_invalid([] { State s; Map(s, {{0x10, 0x20}, {0x18, 0x30}}); }));
	TASK_CHECK(throws_invalid([] { State s; Map(s, {{0x30, 0x20}}); }));
	State ok;
	TASK_CHECK(throws_invalid([&] { Check(ok, {0xfffffff0u, 32, Priv::S, Access::Read}); }));
	return 0;
}

} // namespace

const task_case task_cases[] = {
	{"csr", "basic_write", csr_basic_write},
	{"csr", "rd_equals_rs1", csr_rd_equals_rs1},
	{"csr", "zero_source_suppress", csr_zero_source_suppress},
	{"csr", "nonzero_reg_zero_value", csr_nonzero_reg_zero_value},
	{"csr", "set_clear_and_mask", csr_set_clear_and_mask},
	{"csr", "addr_masking", csr_addr_masking},
	{"csr", "mstatus_rwm", csr_mstatus_rwm},
	{"csr", "six_ops_coverage", csr_six_ops_coverage},
	{"csr", "gpr_arith_and_fence", csr_gpr_arith_and_fence},
	{"locks", "cfg_byte_preserved", locks_cfg_byte_preserved},
	{"locks", "own_addr_frozen", locks_own_addr_frozen},
	{"locks", "tor_successor_freezes_prev", locks_tor_successor_freezes_prev},
	{"locks", "unchanged_steps_retained", locks_unchanged_steps_retained},
	{"priority", "partial_denies_no_stitch", priority_partial_denies_no_stitch},
	{"priority", "no_match_modes", priority_no_match_modes},
	{"priority", "m_bypass_vs_locked", priority_m_bypass_vs_locked},
	{"priority", "mprv_data_vs_fetch", priority_mprv_data_vs_fetch},
	{"priority", "permission_reason", priority_permission_reason},
	{"timeline", "open_then_tighten", timeline_open_then_tighten},
	{"timeline", "inverted_tor", timeline_inverted_tor},
	{"timeline", "max_napot", timeline_max_napot},
	{"timeline", "na4_geometry", timeline_na4_geometry},
	{"timeline", "sparse_ranges_and_merge", timeline_sparse_ranges_and_merge},
	{"errors", "truncated", errors_truncated},
	{"errors", "compressed", errors_compressed},
	{"errors", "illegal_decode", errors_illegal_decode},
	{"errors", "unsupported_op", errors_unsupported_op},
	{"errors", "unknown_csr", errors_unknown_csr},
	{"errors", "reserved_cfg", errors_reserved_cfg},
	{"errors", "reserved_mpp", errors_reserved_mpp},
	{"errors", "no_state_leakage", errors_no_state_leakage},
	{"errors", "input_validation", errors_input_validation},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
