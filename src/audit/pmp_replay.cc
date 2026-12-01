// Offline firmware replay: decodes a straight-line RV32 byte stream with the
// existing rv8 decoder and reconstructs PMP/mstatus CSR state changes. Nothing
// is executed on the host and no machine is emulated beyond the GPR/CSR file.
#include "pmp_internal.h"
#include <cstddef>
#include "host-endian.h"
#include "types.h"
#include "bits.h"
#include "meta.h"
#include "codec.h"
namespace rv8audit {
namespace {
constexpr uint8_t kL = 0x80, kA = 0x18, kW = 2, kR = 1;

bool valid_cfg_byte(uint8_t c) {
	if (c & 0x60) return false;
	if ((c & (kW | kR)) == kW) return false;
	return true;
}

uint32_t read_le32(const std::vector<uint8_t>& code, size_t off) {
	return uint32_t(code[off]) | (uint32_t(code[off + 1]) << 8) |
	       (uint32_t(code[off + 2]) << 16) | (uint32_t(code[off + 3]) << 24);
}

uint32_t read_cfg_csr(const State& st, int index) {
	const int base = index * 4;
	uint32_t v = 0;
	for (int j = 0; j < 4; ++j)
		v |= uint32_t(st.cfg[base + j]) << (8 * j);
	return v;
}

bool addr_frozen(const State& st, int i) {
	if (st.cfg[i] & kL) return true; // own lock
	if (i + 1 < 16 && (st.cfg[i + 1] & kL) &&
	    ((st.cfg[i + 1] & kA) >> 3) == 1)
		return true; // locked TOR successor freezes the previous address
	return false;
}

struct CsrClass { int kind; int index; }; // kind: 0=mstatus 1=cfg 2=addr
bool classify_csr(uint16_t csr, CsrClass& out) {
	if (csr == 0x300) { out = {0, 0}; return true; }
	if (csr >= 0x3a0 && csr <= 0x3a3) { out = {1, csr - 0x3a0}; return true; }
	if (csr >= 0x3b0 && csr <= 0x3bf) { out = {2, csr - 0x3b0}; return true; }
	return false;
}
}

Report Analyze(const std::vector<uint8_t>& code, const State& initial,
               const std::vector<Range>& ranges) {
	validate_state(initial);
	validate_ranges(ranges);

	Report report;
	report.complete = true;
	report.initial = initial;
	report.initial_spans = Map(initial, ranges);
	State st = initial;
	st.x[0] = 0;

	size_t off = 0;
	while (off < code.size()) {
		if (code.size() - off < 4) {
			report.complete = false;
			report.stop_offset = off;
			report.diagnostic = "length";
			break;
		}
		const uint32_t inst = read_le32(code, off);
		if (riscv::inst_length(inst) != 4) {
			report.complete = false;
			report.stop_offset = off;
			report.diagnostic = "length";
			break;
		}
		riscv::decode d;
		riscv::decode_inst_rv32(d, inst);

		switch (d.op) {
		case rv_op_lui:
			if (d.rd) st.x[d.rd] = uint32_t(d.imm);
			break;
		case rv_op_addi:
			if (d.rd) st.x[d.rd] = st.x[d.rs1] + uint32_t(d.imm);
			break;
		case rv_op_andi:
			if (d.rd) st.x[d.rd] = st.x[d.rs1] & uint32_t(d.imm);
			break;
		case rv_op_ori:
			if (d.rd) st.x[d.rd] = st.x[d.rs1] | uint32_t(d.imm);
			break;
		case rv_op_slli:
			if (d.rd) st.x[d.rd] = st.x[d.rs1] << (d.imm & 31);
			break;
		case rv_op_fence:
			break;
		case rv_op_csrrw:
		case rv_op_csrrs:
		case rv_op_csrrc:
		case rv_op_csrrwi:
		case rv_op_csrrsi:
		case rv_op_csrrci: {
			const uint16_t csr = uint16_t(d.imm);
			CsrClass cc;
			if (!classify_csr(csr, cc)) {
				report.complete = false;
				report.stop_offset = off;
				report.diagnostic = "csr";
				goto done;
			}
			// CSRRW(I) always writes; the set/clear forms suppress writes only
			// when the source selector is zero (rs1 register or zimm number).
			const bool immediate = d.op == rv_op_csrrwi ||
			                       d.op == rv_op_csrrsi ||
			                       d.op == rv_op_csrrci;
			const bool write_attempt =
			    (d.op == rv_op_csrrw || d.op == rv_op_csrrwi) || d.rs1 != 0;
			const uint32_t src = immediate ? uint32_t(d.rs1) : st.x[d.rs1];

			uint32_t before = 0;
			if (cc.kind == 0) before = st.mstatus;
			else if (cc.kind == 1) before = read_cfg_csr(st, cc.index);
			else before = st.addr[cc.index];

			uint32_t requested = before;
			if (write_attempt) {
				switch (d.op) {
				case rv_op_csrrw:
				case rv_op_csrrwi:
					requested = src;
					break;
				case rv_op_csrrs:
				case rv_op_csrrsi:
					requested = before | src;
					break;
				default:
					requested = before & ~src;
					break;
				}
			}

			uint32_t after = before;
			uint32_t locked_mask = 0;
			if (cc.kind == 2) {
				const int i = cc.index;
				if (addr_frozen(st, i)) {
					locked_mask = kAddrMask;
				} else {
					after = requested & kAddrMask;
					st.addr[i] = after;
				}
			} else if (cc.kind == 1) {
				const int base = cc.index * 4;
				uint8_t candidate[4];
				for (int j = 0; j < 4; ++j) {
					const uint8_t want = uint8_t(requested >> (8 * j));
					if (st.cfg[base + j] & kL) {
						candidate[j] = st.cfg[base + j];
						locked_mask |= uint32_t(0xff) << (8 * j);
					} else {
						candidate[j] = want;
					}
				}
				for (uint8_t c : candidate)
					if (!valid_cfg_byte(c)) {
						report.complete = false;
						report.stop_offset = off;
						report.diagnostic = "reserved";
						goto done;
					}
				uint32_t effective = 0;
				for (int j = 0; j < 4; ++j) {
					st.cfg[base + j] = candidate[j];
					effective |= uint32_t(candidate[j]) << (8 * j);
				}
				after = effective;
			} else {
				after = requested & kMstatusMask;
				if (((after >> 11) & 3) == 2) {
					report.complete = false;
					report.stop_offset = off;
					report.diagnostic = "reserved";
					goto done;
				}
				st.mstatus = after;
			}

			// The old CSR value reaches rd only after the write side commits;
			// sourcing rs1 first keeps rd == rs1 well defined.
			if (d.rd) st.x[d.rd] = before;
			st.x[0] = 0;

			CsrEvent ev;
			ev.offset = off;
			ev.csr = csr;
			ev.write_attempt = write_attempt;
			ev.before = before;
			ev.requested = requested;
			ev.after = after;
			ev.locked_mask = locked_mask;
			ev.state_after = st;
			ev.spans = Map(st, ranges);
			report.events.push_back(std::move(ev));
			break;
		}
		default:
			report.complete = false;
			report.stop_offset = off;
			if (d.op == rv_op_illegal)
				report.diagnostic = "decode";
			else
				report.diagnostic = "unsupported";
			goto done;
		}
		off += 4;
	}
	if (report.complete) {
		report.stop_offset = code.size();
		report.diagnostic.clear();
	}
done:
	report.final = st;
	return report;
}
}
