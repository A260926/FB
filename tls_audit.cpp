// MIT License

#include "tls_audit.hpp"
#include "elf_parser.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace elf_parser {
namespace {

const uint32_t kLocNone = 0xffffffffu; // section=index=UINT32_MAX for module diagnostics

const uint32_t kDtpmod = R_X86_64_DTPMOD64; // 16
const uint32_t kDtpooff = R_X86_64_DTPOFF64; // 17
const uint32_t kTpoff = R_X86_64_TPOFF64;  // 18

enum ProblemRank {
    P_DUPLICATE = 0,
    P_PAIR = 1,
    P_UNRESOLVED = 2,
    P_SYMBOL = 3,
    P_MIXED_PROVIDER = 4,
    P_TLS_RANGE = 5,
    P_TARGET = 6,
    P_NEEDS_STATIC = 7,
    P_ARITHMETIC = 8
};

const char *problem_code(int rank) {
    switch (rank) {
        case P_PAIR:           return "pair";
        case P_UNRESOLVED:     return "unresolved";
        case P_SYMBOL:         return "symbol";
        case P_MIXED_PROVIDER: return "mixed-provider";
        case P_TLS_RANGE:      return "tls-range";
        case P_TARGET:         return "target";
        case P_NEEDS_STATIC:   return "needs-static";
        case P_ARITHMETIC:     return "arithmetic";
        default:               return "duplicate";
    }
}

std::string hex64(uint64_t x) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%llx", static_cast<unsigned long long>(x));
    return std::string(buf);
}

// ---------------- checked arithmetic: nothing wraps past 64 bits ----------------

bool u64_add(uint64_t a, uint64_t b, uint64_t *out) {
    if (a > UINT64_MAX - b)
        return false;
    *out = a + b;
    return true;
}

bool u64_sub(uint64_t a, uint64_t b, uint64_t *out) {
    if (a < b)
        return false;
    *out = a - b;
    return true;
}

// Exact computation of value + signed addend using a wide-ish manual path.
// rc 0: result is non-negative and fits uint64_t, stored in *nonneg.
// rc 1: result is negative, *neg_mag = -result.
// rc 2: result exceeds UINT64_MAX.
int add_signed_addend(uint64_t value, int64_t addend,
                      uint64_t *nonneg, uint64_t *neg_mag) {
    if (addend >= 0) {
        uint64_t a = static_cast<uint64_t>(addend);
        if (value > UINT64_MAX - a)
            return 2;
        *nonneg = value + a;
        return 0;
    }
    uint64_t mag;
    if (addend == INT64_MIN)
        mag = 1ULL << 63;
    else
        mag = static_cast<uint64_t>(-addend);
    if (value >= mag) {
        *nonneg = value - mag;
        return 0;
    }
    *neg_mag = mag - value;
    return 1;
}

// Compare signed `a` with the exact mathematical sum `b + c`
// (b is int64, c is a non-negative uint64). Returns -1/0/+1 without wrapping.
int cmp_i64_add_u64(int64_t a, int64_t b, uint64_t c) {
    if (a < b)
        return -1; // a - b < 0 <= c
    uint64_t d = static_cast<uint64_t>(a) - static_cast<uint64_t>(b); // exact a-b
    if (d < c) return -1;
    if (d > c) return 1;
    return 0;
}

// Add a signed TP base and a validated block offset, requiring an int64 result.
bool tp_offset_add(int64_t base, uint64_t off, int64_t *out) {
    if (off <= static_cast<uint64_t>(INT64_MAX)) {
        int64_t o = static_cast<int64_t>(off);
        if (base >= 0) {
            if (o > INT64_MAX - base)
                return false;
        } else {
            if (o < INT64_MIN - base)
                return false;
        }
        *out = base + o;
        return true;
    }
    // off >= 2^63: the result only fits int64 when the negative base cancels it.
    if (base >= 0)
        return false;
    uint64_t ab = (base == INT64_MIN) ? (1ULL << 63)
                                      : static_cast<uint64_t>(-base);
    if (off < ab)
        return false;
    uint64_t s = off - ab;
    if (s > static_cast<uint64_t>(INT64_MAX))
        return false;
    *out = static_cast<int64_t>(s);
    return true;
}

bool is_power_of_two(uint64_t x) {
    return x != 0 && (x & (x - 1)) == 0;
}

// ---------------- table-scoped ELF reads through the production parser ----------------

// Read a NUL-terminated string at name_off inside the string table section
// sec_off/sec_size. The terminator must lie inside the section and the file.
bool read_cstr(Elf_parser *img, uint64_t sec_off, uint64_t sec_size,
               uint32_t name_off, std::string &out) {
    if (static_cast<uint64_t>(name_off) >= sec_size)
        return false;
    uint64_t start;
    if (!u64_add(sec_off, name_off, &start))
        return false;
    uint64_t fsize = img->get_file_size();
    if (start >= fsize)
        return false;
    const uint8_t *base = img->get_memory_map();
    uint64_t avail = fsize - start;
    uint64_t n = 0;
    while (n < avail && base[start + n] != 0)
        ++n;
    if (n == avail)
        return false; // no NUL before end of file
    uint64_t nul_rel;
    if (!u64_add(static_cast<uint64_t>(name_off), n, &nul_rel))
        return false;
    if (nul_rel >= sec_size)
        return false; // NUL must stay within the string table section
    out.assign(reinterpret_cast<const char *>(base + start), static_cast<size_t>(n));
    return true;
}

struct SymView {
    uint32_t type = 0;
    uint64_t value = 0;
    uint64_t size = 0;
    uint16_t shndx = SHN_UNDEF;
    std::string name;
};

// Read symbol sym_idx from the symbol table section table_sec. The name is
// read from that table's sh_link string table; indices from other tables are
// never consulted.
bool read_symbol(Elf_parser *img, uint32_t table_sec, uint32_t sym_idx,
                 SymView &out) {
    Elf64_Shdr ts;
    if (!img->elf64_shdr(table_sec, ts))
        return false;
    if (ts.sh_type != SHT_SYMTAB && ts.sh_type != SHT_DYNSYM)
        return false;
    if (ts.sh_size < sizeof(Elf64_Sym))
        return false;
    uint64_t count = ts.sh_size / sizeof(Elf64_Sym);
    if (static_cast<uint64_t>(sym_idx) >= count)
        return false;
    uint64_t off;
    if (!u64_add(ts.sh_offset, static_cast<uint64_t>(sym_idx) * sizeof(Elf64_Sym), &off))
        return false;
    const uint8_t *p = img->elf_bounded_bytes(off, sizeof(Elf64_Sym));
    if (!p)
        return false;
    Elf64_Sym s;
    std::memcpy(&s, p, sizeof(s));
    out.type = ELF64_ST_TYPE(s.st_info);
    out.value = s.st_value;
    out.size = s.st_size;
    out.shndx = s.st_shndx;
    Elf64_Shdr str;
    if (!img->elf64_shdr(static_cast<uint32_t>(ts.sh_link), str))
        return false;
    if (!read_cstr(img, str.sh_offset, str.sh_size, s.st_name, out.name))
        return false;
    return true;
}

// ---------------- per-module model ----------------

struct TlsGeom {
    bool present = false;     // exactly one readable PT_TLS
    bool struct_ok = false;   // filesz <= memsz and p_vaddr + memsz no overflow
    uint32_t count = 0;       // number of PT_TLS program headers seen
    uint64_t vaddr = 0;
    uint64_t filesz = 0;      // initialized template bytes
    uint64_t memsz = 0;       // template + per-thread zero area
    uint64_t align = 0;
};

struct LoadSeg {
    uint64_t lo, hi; // memory interval [p_vaddr, p_vaddr + p_memsz)
};

struct Rec {
    uint32_t sec = 0;     // owning SHT_RELA section
    uint32_t idx = 0;     // zero-based record index inside that section
    uint32_t type = 0;    // 16/17/18
    uint32_t sym = 0;     // ELF64_R_SYM
    uint32_t table = 0;   // sh_link of the owning RELA section
    int64_t addend = 0;   // r_addend (signed)
    uint64_t off = 0;     // r_offset (initiator VA)
    bool duplicate = false;
};

struct Module {
    size_t order = 0;
    std::string name;
    uint64_t id = 0;
    Elf_parser *img = nullptr;
    bool has_static = false;
    int64_t tp_base = 0;

    TlsGeom tls;
    std::vector<LoadSeg> writable;
    std::vector<Rec> recs;

    bool static_diag = false;   // module-level static-layout diagnostic emitted
    bool base_valid = false;    // supplied base usable for TP offsets
    std::string static_reason;
};

struct Diag {
    size_t order;
    uint32_t sec, idx;
    std::string code, detail;
};

struct AccOut {
    size_t order;
    TlsAccess acc;
};

struct Problem {
    int rank;
    std::string detail;
};

struct SlotResolve {
    int problem = -1; // ProblemRank on failure
    std::string detail;
    std::string providerName;
    uint64_t providerId = 0;
    uint64_t symValue = 0;
};

void parse_module(Module &m) {
    Elf64_Ehdr eh;
    if (!m.img->elf64_ehdr(eh))
        return;

    int tls_count = 0;
    Elf64_Phdr tls_ph;
    bool have_tls = false;
    for (uint32_t i = 0; i < eh.e_phnum; ++i) {
        Elf64_Phdr ph;
        if (!m.img->elf64_phdr(i, ph))
            continue;
        if (ph.p_type == PT_TLS) {
            ++tls_count;
            tls_ph = ph;
            have_tls = true;
        }
        if (ph.p_type == PT_LOAD && (ph.p_flags & PF_W)) {
            // Only memory intervals matter for target slot selection.
            if (ph.p_filesz <= ph.p_memsz) {
                uint64_t hi;
                if (u64_add(ph.p_vaddr, ph.p_memsz, &hi))
                    m.writable.push_back(LoadSeg{ph.p_vaddr, hi});
            }
        }
    }

    m.tls.present = (tls_count == 1 && have_tls);
    m.tls.count = static_cast<uint32_t>(tls_count);
    if (m.tls.present) {
        m.tls.vaddr = tls_ph.p_vaddr;
        m.tls.filesz = tls_ph.p_filesz;
        m.tls.memsz = tls_ph.p_memsz;
        m.tls.align = tls_ph.p_align;
        uint64_t hi;
        m.tls.struct_ok = (tls_ph.p_filesz <= tls_ph.p_memsz &&
                           u64_add(tls_ph.p_vaddr, tls_ph.p_memsz, &hi));
    }

    for (uint32_t s = 0; s < eh.e_shnum; ++s) {
        Elf64_Shdr sh;
        if (!m.img->elf64_shdr(s, sh))
            continue;
        if (sh.sh_type != SHT_RELA)
            continue;
        if (sh.sh_size < sizeof(Elf64_Rela))
            continue;
        uint64_t count = sh.sh_size / sizeof(Elf64_Rela);
        for (uint64_t i = 0; i < count; ++i) {
            uint64_t roff;
            if (!u64_add(sh.sh_offset, i * sizeof(Elf64_Rela), &roff))
                break;
            const uint8_t *p = m.img->elf_bounded_bytes(roff, sizeof(Elf64_Rela));
            if (!p)
                break;
            Elf64_Rela r;
            std::memcpy(&r, p, sizeof(r));
            uint32_t type = static_cast<uint32_t>(r.r_info & 0xffffffffULL);
            if (type != kDtpmod && type != kDtpooff && type != kTpoff)
                continue;
            Rec rec;
            rec.sec = s;
            rec.idx = static_cast<uint32_t>(i);
            rec.type = type;
            rec.sym = static_cast<uint32_t>(r.r_info >> 32);
            rec.table = static_cast<uint32_t>(sh.sh_link);
            rec.addend = static_cast<int64_t>(r.r_addend);
            rec.off = r.r_offset;
            m.recs.push_back(rec);
        }
    }

    std::sort(m.recs.begin(), m.recs.end(), [](const Rec &a, const Rec &b) {
        if (a.sec != b.sec) return a.sec < b.sec;
        return a.idx < b.idx;
    });
}

class AuditEngine {
public:
    std::vector<Module> modules;
    std::map<std::string, size_t> byName;
    std::map<std::tuple<std::string, uint32_t, uint32_t>, const TlsBinding *> bindKeys;
    std::vector<Diag> diags;
    std::vector<AccOut> accesses;

    void add_diag(size_t order, uint32_t sec, uint32_t idx,
                  const char *code, const std::string &detail) {
        Diag d;
        d.order = order;
        d.sec = sec;
        d.idx = idx;
        d.code = code;
        d.detail = detail;
        diags.push_back(d);
    }

    void add_access(size_t order, const TlsAccess &a) {
        AccOut o;
        o.order = order;
        o.acc = a;
        accesses.push_back(o);
    }

    // Validate the explicit binding behind a non-zero symbol reference and
    // fully check the request/provider TLS symbol identities and ranges.
    SlotResolve resolve_slot(Module &m, const Rec &r) {
        SlotResolve res;
        auto key = std::make_tuple(m.name, r.table, r.sym);
        auto it = bindKeys.find(key);
        if (it == bindKeys.end()) {
            res.problem = P_UNRESOLVED;
            res.detail = "no explicit binding for key (requester=" + m.name +
                         ", symbol_table=" + std::to_string(r.table) +
                         ", symbol=" + std::to_string(r.sym) + ")";
            return res;
        }
        const TlsBinding &b = *it->second;

        SymView req;
        if (!read_symbol(m.img, b.symbol_table, b.symbol, req)) {
            res.problem = P_SYMBOL;
            res.detail = "request symbol " + std::to_string(b.symbol) +
                         " in symbol table section " + std::to_string(b.symbol_table) +
                         " is not a readable symbol";
            return res;
        }
        if (req.type != STT_TLS) {
            res.problem = P_SYMBOL;
            res.detail = "request symbol '" + req.name +
                         "' is not STT_TLS (st_info type " +
                         std::to_string(static_cast<unsigned>(req.type)) + ")";
            return res;
        }

        auto pm_it = byName.find(b.provider);
        if (pm_it == byName.end()) {
            res.problem = P_UNRESOLVED;
            res.detail = "binding provider module is not an input module: " + b.provider;
            return res;
        }
        Module &pm = modules[pm_it->second];

        SymView prov;
        if (!read_symbol(pm.img, b.provider_table, b.provider_symbol, prov)) {
            res.problem = P_SYMBOL;
            res.detail = "provider symbol " + std::to_string(b.provider_symbol) +
                         " in provider table section " + std::to_string(b.provider_table) +
                         " of module '" + pm.name + "' is not a readable symbol";
            return res;
        }
        if (prov.type != STT_TLS) {
            res.problem = P_SYMBOL;
            res.detail = "provider symbol '" + prov.name +
                         "' is not STT_TLS (st_info type " +
                         std::to_string(static_cast<unsigned>(prov.type)) + ")";
            return res;
        }
        if (prov.name != req.name) {
            res.problem = P_SYMBOL;
            res.detail = "TLS symbol name mismatch: request '" + req.name +
                         "' versus provider '" + prov.name + "'";
            return res;
        }

        Elf64_Shdr psec;
        if (prov.shndx == SHN_UNDEF || !pm.img->elf64_shdr(prov.shndx, psec)) {
            res.problem = P_SYMBOL;
            res.detail = "provider symbol '" + prov.name +
                         "' has no defined ordinary section (st_shndx=" +
                         std::to_string(static_cast<unsigned>(prov.shndx)) + ")";
            return res;
        }
        if ((psec.sh_flags & SHF_TLS) == 0) {
            res.problem = P_SYMBOL;
            res.detail = "provider symbol '" + prov.name +
                         "' is not defined in an SHF_TLS section";
            return res;
        }

        if (!pm.tls.present || !pm.tls.struct_ok) {
            res.problem = P_TLS_RANGE;
            res.detail = "provider module '" + pm.name +
                         "' does not have exactly one usable PT_TLS block";
            return res;
        }

        // The TLS section's interval in PT_TLS block coordinates is
        // sh_addr - PT_TLS.p_vaddr. st_value is already a block offset and
        // must not have sh_addr added to it again.
        uint64_t sec_base;
        if (psec.sh_addr < pm.tls.vaddr ||
            !u64_sub(psec.sh_addr, pm.tls.vaddr, &sec_base)) {
            res.problem = P_TLS_RANGE;
            res.detail = "TLS section sh_addr " + hex64(psec.sh_addr) +
                         " is below PT_TLS.p_vaddr " + hex64(pm.tls.vaddr);
            return res;
        }
        uint64_t sec_end;
        if (!u64_add(sec_base, psec.sh_size, &sec_end)) {
            res.problem = P_ARITHMETIC;
            res.detail = "TLS section block interval arithmetic overflows 64 bits";
            return res;
        }
        uint64_t eff_size = prov.size == 0 ? 1 : prov.size; // zero-size => one byte
        uint64_t sym_end;
        if (!u64_add(prov.value, eff_size, &sym_end)) {
            res.problem = P_ARITHMETIC;
            res.detail = "provider symbol '" + prov.name +
                         "' extent arithmetic overflows 64 bits";
            return res;
        }
        if (prov.value < sec_base || sym_end > sec_end || sym_end > pm.tls.memsz) {
            res.problem = P_TLS_RANGE;
            res.detail = "provider symbol '" + prov.name + "' extent [" +
                         std::to_string(prov.value) + ",+" + std::to_string(eff_size) +
                         ") is outside the PT_TLS block [0," +
                         std::to_string(pm.tls.memsz) + ") or its TLS section interval [" +
                         std::to_string(sec_base) + "," + std::to_string(sec_end) + ")";
            return res;
        }

        res.providerName = pm.name;
        res.providerId = pm.id;
        res.symValue = prov.value;
        return res;
    }

    // Compute the actual access block offset (symbol value + signed addend)
    // with exact wide arithmetic and require it inside [0, memsz).
    int access_offset(uint64_t value, int64_t addend, const TlsGeom &g,
                      uint64_t *out, std::string &detail) {
        uint64_t u = 0, neg_mag = 0;
        int rc = add_signed_addend(value, addend, &u, &neg_mag);
        if (rc == 2) {
            detail = "access offset (st_value + addend) exceeds 64-bit range";
            return P_ARITHMETIC;
        }
        if (rc == 1) {
            detail = "access offset st_value + addend is negative (magnitude " +
                     std::to_string(neg_mag) + ") and outside TLS block [0," +
                     std::to_string(g.memsz) + ")";
            return P_TLS_RANGE;
        }
        if (u >= g.memsz) {
            detail = "access offset " + std::to_string(u) +
                     " is outside TLS block [0," + std::to_string(g.memsz) + ")";
            return P_TLS_RANGE;
        }
        *out = u;
        return -1;
    }

    // Every byte of the slot interval must be covered by exactly one identical
    // writable PT_LOAD memory interval.
    int target_check(const Module &m, uint64_t lo, uint64_t n, std::string &detail) {
        uint64_t hi;
        if (!u64_add(lo, n, &hi)) {
            detail = "target interval starting at " + hex64(lo) +
                     " with length " + std::to_string(n) + " overflows 64 bits";
            return P_ARITHMETIC;
        }
        int containers = 0;
        int intersectors = 0;
        for (size_t i = 0; i < m.writable.size(); ++i) {
            const LoadSeg &L = m.writable[i];
            bool contains = (L.lo <= lo && hi <= L.hi);
            bool intersects = (L.lo < hi && lo < L.hi);
            if (intersects) ++intersectors;
            if (contains) ++containers;
        }
        if (containers == 1 && intersectors == 1)
            return -1;
        detail = "slot [" + hex64(lo) + "," + hex64(hi) +
                 ") is not covered by exactly one writable PT_LOAD "
                 "(containing=" + std::to_string(containers) +
                 ", intersecting=" + std::to_string(intersectors) + ")";
        return P_TARGET;
    }

    static int pick_problem(const std::vector<Problem> &ps, std::string *detail) {
        int best = P_ARITHMETIC;
        std::string best_detail;
        for (size_t i = 0; i < ps.size(); ++i) {
            if (ps[i].rank < best) {
                best = ps[i].rank;
                best_detail = ps[i].detail;
            }
        }
        if (detail) *detail = best_detail;
        return best;
    }

    // Module-level static base validation, alignment congruence and cross
    // module static block overlap.
    void run_static_layout() {
        for (size_t i = 0; i < modules.size(); ++i) {
            Module &m = modules[i];
            if (!m.has_static)
                continue;
            // Multiple (or missing) PT_TLS is an invalid needed structural
            // reference: record processing reports tls-range/symbol. It is not
            // a supplied-base layout defect and must not emit static-layout.
            if (m.tls.count != 1)
                continue;
            bool bad = false;
            std::string reason;

            if (!m.tls.struct_ok) {
                bad = true;
                reason = "PT_TLS geometry invalid (p_filesz > p_memsz or interval overflow)";
            } else {
                uint64_t a = m.tls.align;
                if (a != 0 && a != 1 && !is_power_of_two(a)) {
                    bad = true;
                    reason = "PT_TLS.p_align " + std::to_string(a) +
                             " is neither 0/1 nor a power of two";
                } else if (a != 0 && a != 1) {
                    // Low bits of the two's-complement tp_base give the
                    // mathematical non-negative residue modulo a power of two,
                    // including for negative tp_base.
                    uint64_t base_res = static_cast<uint64_t>(m.tp_base) & (a - 1);
                    uint64_t vaddr_res = m.tls.vaddr & (a - 1);
                    if (base_res != vaddr_res) {
                        bad = true;
                        reason = "tp_base " + std::to_string(m.tp_base) + " mod " +
                                 std::to_string(a) + " = " + std::to_string(base_res) +
                                 " is not congruent with PT_TLS.p_vaddr " +
                                 hex64(m.tls.vaddr) + " mod " + std::to_string(a) +
                                 " = " + std::to_string(vaddr_res);
                    }
                }
                if (!bad && cmp_i64_add_u64(INT64_MAX, m.tp_base, m.tls.memsz) < 0) {
                    bad = true;
                    reason = "static interval [tp_base, tp_base + PT_TLS.memsz) "
                             "overflows the signed 64-bit range";
                }
            }

            m.static_diag = bad;
            m.static_reason = reason;
        }

        // Static blocks share the TP-relative coordinate space and must not
        // intersect. Half-open intervals touch only at endpoints.
        for (size_t i = 0; i < modules.size(); ++i) {
            for (size_t j = i + 1; j < modules.size(); ++j) {
                Module &A = modules[i];
                Module &B = modules[j];
                if (!A.has_static || !B.has_static || !A.tls.present || !B.tls.present)
                    continue;
                bool overlap =
                    cmp_i64_add_u64(A.tp_base, B.tp_base, B.tls.memsz) < 0 &&
                    cmp_i64_add_u64(B.tp_base, A.tp_base, A.tls.memsz) < 0;
                if (!overlap)
                    continue;
                A.static_diag = true;
                B.static_diag = true;
                if (A.static_reason.empty())
                    A.static_reason = "static TLS block intersects module '" + B.name + "'";
                else
                    A.static_reason += "; static TLS block intersects module '" + B.name + "'";
                if (B.static_reason.empty())
                    B.static_reason = "static TLS block intersects module '" + A.name + "'";
                else
                    B.static_reason += "; static TLS block intersects module '" + A.name + "'";
            }
        }

        for (size_t i = 0; i < modules.size(); ++i) {
            Module &m = modules[i];
            m.base_valid = m.has_static && !m.static_diag;
            if (m.static_diag) {
                add_diag(m.order, kLocNone, kLocNone, "static-layout",
                         m.static_reason.empty() ? "invalid static TLS layout"
                                                  : m.static_reason);
            }
        }
    }

    // Any two handled records writing the same 8-byte slot are duplicates;
    // every participating record gets its own diagnostic at its own location.
    void run_duplicates() {
        for (size_t o = 0; o < modules.size(); ++o) {
            Module &m = modules[o];
            std::map<uint64_t, std::vector<size_t> > groups;
            for (size_t i = 0; i < m.recs.size(); ++i)
                groups[m.recs[i].off].push_back(i);
            for (std::map<uint64_t, std::vector<size_t> >::iterator it = groups.begin();
                 it != groups.end(); ++it) {
                if (it->second.size() < 2)
                    continue;
                for (size_t k = 0; k < it->second.size(); ++k) {
                    Rec &r = m.recs[it->second[k]];
                    r.duplicate = true;
                    add_diag(m.order, r.sec, r.idx, "duplicate",
                             "write slot VA " + hex64(r.off) + " is written by " +
                             std::to_string(it->second.size()) +
                             " TLS relocation records in module '" + m.name + "'");
                }
            }
        }
    }

    void process_ie(Module &m, const Rec &r) {
        std::vector<Problem> ps;
        SlotResolve sr;
        uint64_t offset = 0;
        Module *prov = nullptr;

        if (r.sym == 0) {
            ps.push_back(Problem{P_SYMBOL,
                "R_X86_64_TPOFF64 with symbol index 0 has no explicit provider; "
                "a zero-symbol TPOFF is invalid"});
        } else {
            sr = resolve_slot(m, r);
            if (sr.problem >= 0) {
                ps.push_back(Problem{sr.problem, sr.detail});
            } else {
                prov = &modules[byName[sr.providerName]];
                std::string od;
                int rc = access_offset(sr.symValue, r.addend, prov->tls, &offset, od);
                if (rc >= 0)
                    ps.push_back(Problem{rc, od});
            }
        }

        std::string td;
        int tr = target_check(m, r.off, 8, td);
        if (tr >= 0)
            ps.push_back(Problem{tr, td});

        bool static_blocked = false;
        int64_t tp_off = 0;
        bool has_tp = false;
        if (prov != nullptr) {
            if (!prov->has_static) {
                ps.push_back(Problem{P_NEEDS_STATIC,
                    "IE reference to provider '" + prov->name +
                    "' has no supplied static tp_base; the TP offset cannot be computed"});
            } else if (!prov->base_valid) {
                // The module-level static-layout diagnostic already covers this;
                // do not add needs-static and do not publish the IE result.
                static_blocked = true;
            } else {
                if (!tp_offset_add(prov->tp_base, offset, &tp_off)) {
                    ps.push_back(Problem{P_ARITHMETIC,
                        "TP offset (tp_base + tls_offset) overflows the int64 range"});
                } else {
                    has_tp = true;
                }
            }
        }

        if (!ps.empty()) {
            std::string detail;
            int code = pick_problem(ps, &detail);
            add_diag(m.order, r.sec, r.idx, problem_code(code), detail);
            return;
        }
        if (static_blocked)
            return;

        TlsAccess a;
        a.requester = m.name;
        a.provider = prov != nullptr ? prov->name : sr.providerName;
        a.model = "IE";
        a.target = r.off;
        a.module_id = prov != nullptr ? prov->id : 0;
        a.tls_offset = offset;
        a.has_tp_offset = has_tp;
        a.tp_offset = tp_off;
        a.section = r.sec;
        a.index = r.idx;
        add_access(m.order, a);
    }

    // Analyze one address-paired GD double slot. All pair-level diagnostics are
    // located at the DTPMOD record (d).
    void process_gd(Module &m, const Rec &d, const Rec &p) {
        std::vector<Problem> ps;
        std::string d_name, p_name;
        uint64_t d_id = 0, p_id = 0;
        uint64_t offset = 0;
        Module *prov = nullptr;

        if (d.addend != 0) {
            ps.push_back(Problem{P_SYMBOL,
                "R_X86_64_DTPMOD64 addend must be 0, got " +
                std::to_string(d.addend)});
        }

        if (d.sym == 0) {
            d_name = m.name;
            d_id = m.id; // current module
        } else {
            SlotResolve rd = resolve_slot(m, d);
            if (rd.problem >= 0)
                ps.push_back(Problem{rd.problem, rd.detail});
            else {
                d_name = rd.providerName;
                d_id = rd.providerId;
            }
        }

        if (p.sym == 0) {
            p_name = m.name;
            p_id = m.id; // current module TLS block plus addend
            if (!m.tls.present || !m.tls.struct_ok) {
                ps.push_back(Problem{P_TLS_RANGE,
                    "DTPOFF symbol 0 refers to the current module '" + m.name +
                    "' which has no usable PT_TLS block"});
            } else {
                std::string od;
                int rc = access_offset(0, p.addend, m.tls, &offset, od);
                if (rc >= 0)
                    ps.push_back(Problem{rc, od});
            }
            prov = &m;
        } else {
            SlotResolve rp = resolve_slot(m, p);
            if (rp.problem >= 0) {
                ps.push_back(Problem{rp.problem, rp.detail});
            } else {
                p_name = rp.providerName;
                p_id = rp.providerId;
                prov = &modules[byName[rp.providerName]];
                std::string od;
                int rc = access_offset(rp.symValue, p.addend, prov->tls, &offset, od);
                if (rc >= 0)
                    ps.push_back(Problem{rc, od});
            }
        }

        if (!d_name.empty() && !p_name.empty() &&
            (d_name != p_name || d_id != p_id)) {
            ps.push_back(Problem{P_MIXED_PROVIDER,
                "GD double slot joins DTPMOD provider '" + d_name +
                "' (module_id=" + std::to_string(d_id) +
                ") with DTPOFF provider '" + p_name +
                "' (module_id=" + std::to_string(p_id) +
                "); equal names/offsets across modules do not make one provider"});
        }

        std::string td;
        int tr = target_check(m, d.off, 16, td); // whole 16-byte pair
        if (tr >= 0)
            ps.push_back(Problem{tr, td});

        if (!ps.empty()) {
            std::string detail;
            int code = pick_problem(ps, &detail);
            add_diag(m.order, d.sec, d.idx, problem_code(code), detail);
            return;
        }

        Module &pm = modules[byName[d_name]];
        TlsAccess a;
        a.requester = m.name;
        a.provider = d_name;
        a.model = "GD";
        a.target = d.off;
        a.module_id = d_id;
        a.tls_offset = offset;
        a.section = d.sec;
        a.index = d.idx;
        if (pm.has_static && pm.base_valid) {
            int64_t tp = 0;
            if (!tp_offset_add(pm.tp_base, offset, &tp)) {
                add_diag(m.order, d.sec, d.idx, "arithmetic",
                         "GD TP offset (tp_base + tls_offset) overflows int64");
                return;
            }
            a.has_tp_offset = true;
            a.tp_offset = tp;
        } else {
            // GD still publishes module_id + block offset without a usable base.
            a.has_tp_offset = false;
            a.tp_offset = 0;
        }
        add_access(m.order, a);
    }

    void run_module_records(Module &m) {
        std::map<uint64_t, std::vector<size_t> > dtpmod_by_off;
        std::map<uint64_t, std::vector<size_t> > dtpooff_by_off;
        for (size_t i = 0; i < m.recs.size(); ++i) {
            if (m.recs[i].type == kDtpmod)
                dtpmod_by_off[m.recs[i].off].push_back(i);
            else if (m.recs[i].type == kDtpooff)
                dtpooff_by_off[m.recs[i].off].push_back(i);
        }

        // IE references are independent 8-byte slots.
        for (size_t i = 0; i < m.recs.size(); ++i) {
            const Rec &r = m.recs[i];
            if (r.type == kTpoff && !r.duplicate)
                process_ie(m, r);
        }

        // GD pairing is purely by target VA: the DTPOFF slot must sit exactly
        // at DTPMOD VA + 8, independent of record order or RELA section.
        for (size_t i = 0; i < m.recs.size(); ++i) {
            const Rec &d = m.recs[i];
            if (d.type != kDtpmod || d.duplicate)
                continue;
            uint64_t mid;
            if (!u64_add(d.off, 8, &mid)) {
                add_diag(m.order, d.sec, d.idx, "arithmetic",
                         "DTPMOD VA " + hex64(d.off) + " + 8 overflows 64 bits");
                continue;
            }
            std::map<uint64_t, std::vector<size_t> >::iterator it = dtpooff_by_off.find(mid);
            if (it == dtpooff_by_off.end() || it->second.empty()) {
                add_diag(m.order, d.sec, d.idx, "pair",
                         "missing DTPOFF write slot at DTPMOD VA + 8 = " + hex64(mid));
                continue;
            }
            if (it->second.size() >= 2) {
                add_diag(m.order, d.sec, d.idx, "pair",
                         "DTPMOD VA + 8 = " + hex64(mid) +
                         " has " + std::to_string(it->second.size()) +
                         " DTPOFF write slots instead of exactly one");
                continue;
            }
            const Rec &p = m.recs[it->second[0]];
            process_gd(m, d, p);
        }

        // Orphan DTPOFF: no DTPMOD write slot at its VA - 8.
        for (size_t i = 0; i < m.recs.size(); ++i) {
            const Rec &p = m.recs[i];
            if (p.type != kDtpooff || p.duplicate)
                continue;
            uint64_t prev;
            if (!u64_sub(p.off, 8, &prev)) {
                add_diag(m.order, p.sec, p.idx, "pair",
                         "orphan DTPOFF at " + hex64(p.off) +
                         ": VA - 8 is not representable");
                continue;
            }
            if (dtpmod_by_off.find(prev) == dtpmod_by_off.end()) {
                add_diag(m.order, p.sec, p.idx, "pair",
                         "orphan DTPOFF at " + hex64(p.off) +
                         ": no DTPMOD write slot at VA - 8 = " + hex64(prev));
            }
        }
    }

    TlsReport build_report() {
        std::sort(diags.begin(), diags.end(), [](const Diag &a, const Diag &b) {
            if (a.order != b.order) return a.order < b.order;
            if (a.sec != b.sec) return a.sec < b.sec;
            if (a.idx != b.idx) return a.idx < b.idx;
            return a.code < b.code;
        });
        std::sort(accesses.begin(), accesses.end(), [](const AccOut &a, const AccOut &b) {
            if (a.order != b.order) return a.order < b.order;
            if (a.acc.section != b.acc.section) return a.acc.section < b.acc.section;
            return a.acc.index < b.acc.index;
        });

        TlsReport rep;
        for (size_t i = 0; i < diags.size(); ++i) {
            const Diag &d = diags[i];
            TlsDiagnostic td;
            td.module = modules[d.order].name;
            td.code = d.code;
            td.section = d.sec;
            td.index = d.idx;
            td.detail = d.detail;
            rep.diagnostics.push_back(td);
        }
        for (size_t i = 0; i < accesses.size(); ++i)
            rep.accesses.push_back(accesses[i].acc);
        return rep;
    }
};

} // anonymous namespace

TlsReport audit_tls(const std::vector<TlsInput> &inputs,
                    const std::vector<TlsBinding> &bindings) {
    // ---- input validation: contract violations throw invalid_argument ----
    std::map<std::string, size_t> name_index;
    std::set<uint64_t> seen_ids;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const TlsInput &in = inputs[i];
        if (in.image == nullptr)
            throw std::invalid_argument("TlsInput.image must be a created Elf_parser object");
        if (in.module_id == 0)
            throw std::invalid_argument("TlsInput.module_id must be non-zero");
        if (!name_index.insert(std::make_pair(in.name, i)).second)
            throw std::invalid_argument("duplicate TLS input module name: " + in.name);
        if (!seen_ids.insert(in.module_id).second)
            throw std::invalid_argument("duplicate TLS input module_id: " +
                                        std::to_string(in.module_id));
    }

    std::map<std::tuple<std::string, uint32_t, uint32_t>, const TlsBinding *> key_map;
    for (size_t i = 0; i < bindings.size(); ++i) {
        const TlsBinding &b = bindings[i];
        if (name_index.find(b.requester) == name_index.end())
            throw std::invalid_argument("TlsBinding requester module is not an input module: " +
                                        b.requester);
        if (name_index.find(b.provider) == name_index.end())
            throw std::invalid_argument("TlsBinding provider module is not an input module: " +
                                        b.provider);
        std::tuple<std::string, uint32_t, uint32_t> key =
            std::make_tuple(b.requester, b.symbol_table, b.symbol);
        if (!key_map.insert(std::make_pair(key, &b)).second)
            throw std::invalid_argument(
                "duplicate TLS binding key (requester, symbol_table, symbol): " +
                b.requester);
    }

    AuditEngine engine;
    engine.byName = name_index;
    engine.bindKeys = key_map;
    for (size_t i = 0; i < inputs.size(); ++i) {
        Module m;
        m.order = i;
        m.name = inputs[i].name;
        m.id = inputs[i].module_id;
        m.img = inputs[i].image;
        m.has_static = inputs[i].has_static;
        m.tp_base = inputs[i].tp_base;
        engine.modules.push_back(std::move(m));
    }
    for (size_t i = 0; i < engine.modules.size(); ++i)
        parse_module(engine.modules[i]);

    engine.run_static_layout();
    engine.run_duplicates();
    for (size_t i = 0; i < engine.modules.size(); ++i)
        engine.run_module_records(engine.modules[i]);

    return engine.build_report();
}

} // namespace elf_parser
