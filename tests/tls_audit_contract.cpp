// Contract tests for elf_parser::audit_tls.
//
// Registered with task_support/check.h under the three required groups:
//   pairs         - GD double-slot pairing mechanics
//   coordinates   - module id / block offset / negative TP offset geometry
//   diagnostics   - codes, locations, ordering, validation and getter stability
//
// Every case uses the task's check.h TASK_CHECK harness; the fixed driver
// (task_support/driver.c) runs all registered cases and requires each group to
// have non-empty cases and checks.

#include "../task_support/check.h"
#include "../tls_audit.hpp"
#include "../elf_parser.hpp"
#include "../task_support/fixture.hpp"

#include <elf.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace elf_parser;

namespace {

// ---------------------------------------------------------------------------
// Minimal in-memory ELF64 little-endian x86-64 ET_DYN builder used by the
// contract cases. It writes ordinary section numbers and SHT_RELA tables and
// is only a test fixture generator: the audit itself still reads through the
// production Elf_parser object.
// ---------------------------------------------------------------------------
struct Builder {
    using Bytes = std::vector<unsigned char>;

    Bytes b;
    size_t bump;
    std::string shstr;

    struct Sec {
        std::string name;
        uint32_t type = 0;
        uint32_t name_off = 0;
        uint64_t flags = 0, addr = 0, size = 0, link = 0, info = 0;
        uint64_t offset = 0, align = 8, entsize = 0;
    };
    std::vector<Sec> secs;
    std::vector<Elf64_Phdr> phs;

    Builder(size_t size = 0x2000) : b(size, 0), bump(0x200) {
        secs.push_back(Sec()); // section 0: SHT_NULL
        shstr.push_back('\0');
        Sec sh;
        sh.name = ".shstrtab";
        sh.type = SHT_STRTAB;
        sh.align = 1;
        sh.name_off = intern_name(".shstrtab");
        secs.push_back(sh); // section 1: .shstrtab
    }

    uint32_t intern_name(const std::string &n) {
        uint32_t off = static_cast<uint32_t>(shstr.size());
        shstr.insert(shstr.end(), n.begin(), n.end());
        shstr.push_back('\0');
        return off;
    }

    uint64_t put(const void *p, size_t n, size_t al = 1) {
        size_t off = (bump + al - 1) & ~(al - 1);
        if (off + n > 0x1000 || off + n > b.size())
            throw std::runtime_error("Builder data overflow");
        std::memcpy(b.data() + off, p, n);
        bump = off + n;
        return static_cast<uint64_t>(off);
    }

    uint32_t add_section(const std::string &name, uint32_t type, uint64_t flags,
                         uint64_t addr, uint64_t size, uint64_t link,
                         uint64_t entsize, uint64_t align) {
        Sec s;
        s.name = name;
        s.type = type;
        s.flags = flags;
        s.addr = addr;
        s.size = size;
        s.link = link;
        s.entsize = entsize;
        s.align = align;
        s.name_off = intern_name(name);
        secs.push_back(s);
        return static_cast<uint32_t>(secs.size() - 1);
    }

    uint32_t add_strtab(const std::string &name,
                        const std::vector<std::string> &names,
                        std::vector<uint32_t> &name_offs) {
        Bytes blob;
        blob.push_back(0); // offset 0 is the empty string
        name_offs.assign(names.size(), 0);
        for (size_t i = 0; i < names.size(); ++i) {
            name_offs[i] = static_cast<uint32_t>(blob.size());
            blob.insert(blob.end(), names[i].begin(), names[i].end());
            blob.push_back(0);
        }
        uint64_t off = put(blob.data(), blob.size(), 1);
        uint32_t idx = add_section(name, SHT_STRTAB, 0, 0, blob.size(), 0, 0, 1);
        secs[idx].offset = off;
        return idx;
    }

    struct SymSpec {
        uint32_t name;
        uint8_t info;
        uint16_t shndx;
        uint64_t value;
        uint64_t size;
        uint8_t other; // zero (STV_DEFAULT) when omitted by aggregate init
    };

    uint32_t add_symtab(const std::string &name, uint32_t str_link,
                        const std::vector<SymSpec> &syms) {
        Bytes blob(syms.size() * sizeof(Elf64_Sym), 0);
        for (size_t i = 0; i < syms.size(); ++i) {
            Elf64_Sym s;
            std::memset(&s, 0, sizeof(s));
            s.st_name = syms[i].name;
            s.st_info = syms[i].info;
            s.st_other = syms[i].other;
            s.st_shndx = syms[i].shndx;
            s.st_value = syms[i].value;
            s.st_size = syms[i].size;
            std::memcpy(blob.data() + i * sizeof(Elf64_Sym), &s, sizeof(s));
        }
        uint64_t off = put(blob.data(), blob.size(), 8);
        uint32_t idx = add_section(name, SHT_SYMTAB, 0, 0, blob.size(),
                                    str_link, sizeof(Elf64_Sym), 8);
        secs[idx].offset = off;
        return idx;
    }

    uint32_t add_rela(const std::string &name, uint32_t sym_link,
                     const std::vector<Elf64_Rela> &relas) {
        Bytes blob(relas.size() * sizeof(Elf64_Rela), 0);
        for (size_t i = 0; i < relas.size(); ++i)
            std::memcpy(blob.data() + i * sizeof(Elf64_Rela), &relas[i],
                        sizeof(Elf64_Rela));
        uint64_t off = put(blob.data(), blob.size(), 8);
        uint32_t idx = add_section(name, SHT_RELA, 0, 0, blob.size(),
                                  sym_link, sizeof(Elf64_Rela), 8);
        secs[idx].offset = off;
        return idx;
    }

    uint32_t add_data_section(const std::string &name, uint32_t type,
                              uint64_t flags, uint64_t addr, const Bytes &data,
                              uint64_t align = 8) {
        uint64_t off = put(data.data(), data.size(), static_cast<size_t>(align));
        uint32_t idx = add_section(name, type, flags, addr, data.size(), 0, 0, align);
        secs[idx].offset = off;
        return idx;
    }

    uint32_t add_nobits_section(const std::string &name, uint64_t flags,
                                uint64_t addr, uint64_t size, uint64_t align = 8) {
        return add_section(name, SHT_NOBITS, flags, addr, size, 0, 0, align);
    }

    void add_load(uint32_t flags, uint64_t vaddr, uint64_t filesz,
                  uint64_t memsz, uint64_t align = 1, uint64_t offset = 0x200) {
        Elf64_Phdr p;
        std::memset(&p, 0, sizeof(p));
        p.p_type = PT_LOAD;
        p.p_flags = flags;
        p.p_offset = offset;
        p.p_vaddr = vaddr;
        p.p_paddr = vaddr;
        p.p_filesz = filesz;
        p.p_memsz = memsz;
        p.p_align = align;
        phs.push_back(p);
    }

    void add_tls(uint64_t vaddr, uint64_t filesz, uint64_t memsz,
                 uint64_t align = 16, uint64_t offset = 0x200) {
        Elf64_Phdr p;
        std::memset(&p, 0, sizeof(p));
        p.p_type = PT_TLS;
        p.p_flags = PF_R;
        p.p_offset = offset;
        p.p_vaddr = vaddr;
        p.p_paddr = vaddr;
        p.p_filesz = filesz;
        p.p_memsz = memsz;
        p.p_align = align;
        phs.push_back(p);
    }

    void save(const std::string &path) {
        Bytes ss(shstr.begin(), shstr.end());
        uint64_t ss_off = put(ss.data(), ss.size(), 1);
        if (secs.size() > 1 && secs[1].name == ".shstrtab") {
            secs[1].offset = ss_off;
            secs[1].size = ss.size();
        }

        Elf64_Ehdr e;
        std::memset(&e, 0, sizeof(e));
        std::memcpy(e.e_ident, ELFMAG, SELFMAG);
        e.e_ident[EI_CLASS] = ELFCLASS64;
        e.e_ident[EI_DATA] = ELFDATA2LSB;
        e.e_ident[EI_VERSION] = EV_CURRENT;
        e.e_type = ET_DYN;
        e.e_machine = EM_X86_64;
        e.e_version = EV_CURRENT;
        e.e_ehsize = sizeof(Elf64_Ehdr);
        e.e_phoff = 0x40;
        e.e_phentsize = sizeof(Elf64_Phdr);
        e.e_phnum = static_cast<uint16_t>(phs.size());
        e.e_shoff = 0x1000;
        e.e_shentsize = sizeof(Elf64_Shdr);
        e.e_shnum = static_cast<uint16_t>(secs.size());
        e.e_shstrndx = 1;
        std::memcpy(b.data(), &e, sizeof(e));

        for (size_t i = 0; i < phs.size(); ++i)
            std::memcpy(b.data() + 0x40 + i * sizeof(Elf64_Phdr), &phs[i],
                        sizeof(Elf64_Phdr));

        for (size_t i = 0; i < secs.size(); ++i) {
            Elf64_Shdr s;
            std::memset(&s, 0, sizeof(s));
            s.sh_name = secs[i].name_off;
            s.sh_type = secs[i].type;
            s.sh_flags = secs[i].flags;
            s.sh_addr = secs[i].addr;
            s.sh_offset = secs[i].offset;
            s.sh_size = secs[i].size;
            s.sh_link = static_cast<uint32_t>(secs[i].link);
            s.sh_info = static_cast<uint32_t>(secs[i].info);
            s.sh_addralign = secs[i].align;
            s.sh_entsize = secs[i].entsize;
            std::memcpy(b.data() + 0x1000 + i * sizeof(Elf64_Shdr), &s,
                        sizeof(Elf64_Shdr));
        }
        fixture::save(path, b);
    }
};

struct BaseLayout {
    uint32_t tdata;
    uint32_t tbss;
    uint32_t strtab;
    uint32_t symtab;
};

// Standard small TLS module: PT_TLS at vaddr/memsz/align with a 16-byte
// template in .tdata and a zero region in .tbss, plus one TLS symbol
// "tls_cell" at block offset 8 size 8 (symtab index 1).
BaseLayout build_base(Builder &B, uint64_t tls_vaddr = 0x5080,
                      uint64_t memsz = 0x40, uint64_t tls_align = 16) {
    Builder::Bytes tmpl(16, 0x41);
    for (size_t i = 0; i < tmpl.size(); ++i) tmpl[i] = static_cast<unsigned char>(0x40 + i);
    uint32_t tdata = B.add_data_section(".tdata", SHT_PROGBITS,
                                        SHF_ALLOC | SHF_WRITE | SHF_TLS,
                                        tls_vaddr, tmpl, 8);
    uint32_t tbss = 0;
    if (memsz > 0x10) {
        tbss = B.add_nobits_section(".tbss", SHF_ALLOC | SHF_WRITE | SHF_TLS,
                                    tls_vaddr + 0x10, memsz - 0x10, 8);
    }
    std::vector<uint32_t> noff;
    uint32_t strtab = B.add_strtab(".strtab", std::vector<std::string>(1, "tls_cell"), noff);
    std::vector<Builder::SymSpec> syms;
    syms.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    syms.push_back(Builder::SymSpec{noff[0],
                                    static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tdata), 8, 8});
    uint32_t symtab = B.add_symtab(".symtab", strtab, syms);

    B.add_load(PF_R | PF_W, 0x5000, 0x100, 0x200, 1);
    B.add_tls(tls_vaddr, 0x10, memsz, tls_align);
    BaseLayout L{tdata, tbss, strtab, symtab};
    return L;
}

Elf64_Rela rela(uint64_t off, uint32_t sym, uint32_t type, int64_t addend) {
    Elf64_Rela r;
    std::memset(&r, 0, sizeof(r));
    r.r_offset = off;
    r.r_info = ELF64_R_INFO(sym, type);
    r.r_addend = addend;
    return r;
}

TlsBinding self_binding(const std::string &mod, uint32_t symtab, uint32_t sym) {
    return TlsBinding{mod, symtab, sym, mod, symtab, sym};
}

bool file_bytes_equal(const std::string &path, const std::vector<unsigned char> &snap) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    std::vector<unsigned char> cur((std::istreambuf_iterator<char>(f)),
                                    std::istreambuf_iterator<char>());
    return cur == snap;
}

template <class F>
bool threw_invalid_argument(F fn) {
    try {
        fn();
    } catch (const std::invalid_argument &) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

const TlsDiagnostic *find_diag(const TlsReport &r, uint32_t index) {
    for (size_t i = 0; i < r.diagnostics.size(); ++i)
        if (r.diagnostics[i].index == index)
            return &r.diagnostics[i];
    return nullptr;
}

// ---------------------------------------------------------------------------
// Group: pairs
// ---------------------------------------------------------------------------

static int tc_pairs_happy(void) {
    const std::string path = ".task-build/ct-pairs-happy.elf";
    fixture::save(path, fixture::tls());
    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"one", &img, 7, true, -64}};
    std::vector<TlsBinding> b{TlsBinding{"one", 3, 1, "one", 3, 1}};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 2);
    if (r.accesses.size() == 2) {
        TASK_CHECK(r.accesses[0].model == "GD");
        TASK_CHECK(r.accesses[1].model == "IE");
        for (size_t i = 0; i < 2; ++i) {
            const TlsAccess &a = r.accesses[i];
            TASK_CHECK(a.requester == "one");
            TASK_CHECK(a.provider == "one");
            TASK_CHECK(a.module_id == 7);
            TASK_CHECK(a.tls_offset == 10);
            TASK_CHECK(a.has_tp_offset);
            TASK_CHECK(a.tp_offset == -54);
            TASK_CHECK(a.section == 4);
        }
        TASK_CHECK(r.accesses[0].target == 0x5000);
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[1].target == 0x5010);
        TASK_CHECK(r.accesses[1].index == 2);
    }
    return 0;
}

static int tc_pairs_shuffled(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> relas;
    relas.push_back(rela(0x5008, 1, R_X86_64_DTPOFF64, 2)); // index 0: DTPOFF first
    relas.push_back(rela(0x5000, 1, R_X86_64_DTPMOD64, 0)); // index 1: DTPMOD
    relas.push_back(rela(0x5010, 1, R_X86_64_TPOFF64, 2));  // index 2: IE
    uint32_t rela_sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-pairs-shuffled.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 2);
    if (r.accesses.size() == 2) {
        TASK_CHECK(r.accesses[0].model == "GD");
        TASK_CHECK(r.accesses[0].section == rela_sec);
        TASK_CHECK(r.accesses[0].index == 1); // location is the DTPMOD record
        TASK_CHECK(r.accesses[0].target == 0x5000);
        TASK_CHECK(r.accesses[0].tls_offset == 10);
        TASK_CHECK(r.accesses[0].tp_offset == -54);
        TASK_CHECK(r.accesses[1].model == "IE");
        TASK_CHECK(r.accesses[1].index == 2);
        TASK_CHECK(r.accesses[1].target == 0x5010);
    }
    return 0;
}

static int tc_pairs_cross_sections(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> a_relas{rela(0x5000, 1, R_X86_64_DTPMOD64, 0)};
    uint32_t rela_a = B.add_rela(".rela.a", L.symtab, a_relas);
    std::vector<Elf64_Rela> b_relas{
        rela(0x5008, 1, R_X86_64_DTPOFF64, 2),
        rela(0x5010, 1, R_X86_64_TPOFF64, 2)};
    uint32_t rela_b = B.add_rela(".rela.b", L.symtab, b_relas);
    const std::string path = ".task-build/ct-pairs-cross.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 2);
    if (r.accesses.size() == 2) {
        TASK_CHECK(r.accesses[0].model == "GD");
        TASK_CHECK(r.accesses[0].section == rela_a); // DTPMOD lives in section A
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].tls_offset == 10);
        TASK_CHECK(r.accesses[1].model == "IE");
        TASK_CHECK(r.accesses[1].section == rela_b); // IE in section B
        TASK_CHECK(r.accesses[1].index == 1);
    }
    return 0;
}

static int tc_pairs_duplicates_and_orphans(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> relas;
    relas.push_back(rela(0x5000, 1, R_X86_64_DTPMOD64, 0)); // 0 good DTPMOD
    relas.push_back(rela(0x5008, 1, R_X86_64_DTPOFF64, 2)); // 1 good DTPOFF
    relas.push_back(rela(0x5100, 1, R_X86_64_DTPMOD64, 0)); // 2 duplicate DTPMOD
    relas.push_back(rela(0x5100, 1, R_X86_64_DTPMOD64, 0)); // 3 duplicate DTPMOD
    relas.push_back(rela(0x5108, 1, R_X86_64_DTPOFF64, 2)); // 4 their DTPOFF
    relas.push_back(rela(0x5200, 1, R_X86_64_DTPMOD64, 0)); // 5 missing partner
    relas.push_back(rela(0x5308, 1, R_X86_64_DTPOFF64, 2)); // 6 orphan DTPOFF
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-pairs-dup.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.accesses.size() == 1); // only the good pair survives
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].model == "GD");
        TASK_CHECK(r.accesses[0].section == sec);
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].tls_offset == 10);
    }
    TASK_CHECK(r.diagnostics.size() == 4);
    const TlsDiagnostic *d2 = find_diag(r, 2);
    const TlsDiagnostic *d3 = find_diag(r, 3);
    const TlsDiagnostic *d5 = find_diag(r, 5);
    const TlsDiagnostic *d6 = find_diag(r, 6);
    TASK_CHECK(d2 != nullptr && d2->code == "duplicate" && d2->section == sec);
    TASK_CHECK(d3 != nullptr && d3->code == "duplicate" && d3->section == sec);
    TASK_CHECK(d5 != nullptr && d5->code == "pair" && d5->section == sec);
    TASK_CHECK(d6 != nullptr && d6->code == "pair" && d6->section == sec);
    for (size_t i = 0; i < r.diagnostics.size(); ++i)
        TASK_CHECK(r.diagnostics[i].module == "m");
    return 0;
}

static int tc_pairs_same_cell_preserved(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> relas;
    relas.push_back(rela(0x5000, 1, R_X86_64_DTPMOD64, 0)); // pair 1 DTPMOD
    relas.push_back(rela(0x5008, 1, R_X86_64_DTPOFF64, 2)); // pair 1 DTPOFF
    relas.push_back(rela(0x5020, 1, R_X86_64_DTPMOD64, 0)); // pair 2 DTPMOD
    relas.push_back(rela(0x5028, 1, R_X86_64_DTPOFF64, 2)); // pair 2 DTPOFF
    relas.push_back(rela(0x5040, 1, R_X86_64_TPOFF64, 2));  // IE same cell
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-pairs-cell.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 3); // two GD uses + one IE, none deduplicated
    uint64_t targets[3] = {0x5000, 0x5020, 0x5040};
    uint32_t idxs[3] = {0, 2, 4};
    for (size_t i = 0; i < 3; ++i) {
        TASK_CHECK(r.accesses[i].target == targets[i]);
        TASK_CHECK(r.accesses[i].section == sec);
        TASK_CHECK(r.accesses[i].index == idxs[i]);
        TASK_CHECK(r.accesses[i].module_id == 7);
        TASK_CHECK(r.accesses[i].tls_offset == 10);
        TASK_CHECK(r.accesses[i].has_tp_offset);
        TASK_CHECK(r.accesses[i].tp_offset == -54);
    }
    TASK_CHECK(r.accesses[0].model == "GD" && r.accesses[1].model == "GD" &&
               r.accesses[2].model == "IE");
    return 0;
}

static int tc_pairs_mixed_named_modules(void) {
    // Requester module "one" (id 7) has TWO symbol tables: the main .symtab
    // (index L.symtab, sh_link of .rela.got) holding the DTPMOD/IE symbol 1,
    // and a second .symtab2 (index symA2b, sh_link of .rela.dt) holding a
    // same-named "tls_cell" at the same block offset. The DTPOFF lives in the
    // second RELA section so its binding key uses the second table identity;
    // the explicit binding points it at module "two" (id 9) whose provider
    // symbol is also named "tls_cell" at offset 8. Equal name and offset in a
    // different module must produce mixed-provider, never a merged answer.
    Builder A;
    BaseLayout L = build_base(A);
    std::vector<uint32_t> offs2;
    uint32_t str2b = A.add_strtab(".strtab2",
                                  std::vector<std::string>(1, "tls_cell"), offs2);
    std::vector<Builder::SymSpec> sy2;
    sy2.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    sy2.push_back(Builder::SymSpec{offs2[0],
                                   static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                   static_cast<uint16_t>(L.tdata), 8, 8});
    uint32_t symA2b = A.add_symtab(".symtab2", str2b, sy2);
    std::vector<Elf64_Rela> ra_main{
        rela(0x5000, 1, R_X86_64_DTPMOD64, 0),  // idx0 DTPMOD -> main table sym1
        rela(0x5010, 1, R_X86_64_TPOFF64, 2)};  // idx1 IE -> main table sym1
    uint32_t rela_main = A.add_rela(".rela.got", L.symtab, ra_main);
    std::vector<Elf64_Rela> ra_dt{
        rela(0x5008, 1, R_X86_64_DTPOFF64, 2)}; // idx0 DTPOFF -> .symtab2 sym1
    uint32_t rela_dt = A.add_rela(".rela.dt", symA2b, ra_dt);
    const std::string pathA = ".task-build/ct-pairs-mixed-a.elf";
    A.save(pathA);

    Builder B;
    BaseLayout LB = build_base(B);
    const std::string pathB = ".task-build/ct-pairs-mixed-b.elf";
    B.save(pathB);

    std::string sa = pathA, sb = pathB;
    Elf_parser imgA(sa), imgB(sb);
    std::vector<TlsInput> in{
        TlsInput{"one", &imgA, 7, true, -64},
        TlsInput{"two", &imgB, 9, true, -128}};
    std::vector<TlsBinding> b{
        TlsBinding{"one", L.symtab, 1, "one", L.symtab, 1},
        TlsBinding{"one", symA2b, 1, "two", LB.symtab, 1}};

    TlsReport r = audit_tls(in, b);
    TASK_CHECK(r.diagnostics.size() == 1);
    if (r.diagnostics.size() == 1) {
        TASK_CHECK(r.diagnostics[0].code == "mixed-provider");
        TASK_CHECK(r.diagnostics[0].module == "one");
        TASK_CHECK(r.diagnostics[0].section == rela_main); // DTPMOD location
        TASK_CHECK(r.diagnostics[0].index == 0);
    }
    TASK_CHECK(r.accesses.size() == 1);
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].model == "IE");
        TASK_CHECK(r.accesses[0].section == rela_main);
        TASK_CHECK(r.accesses[0].index == 1); // TPOFF is record index 1 in .rela.got
        TASK_CHECK(r.accesses[0].module_id == 7);
        TASK_CHECK(r.accesses[0].tls_offset == 10);
        TASK_CHECK(r.accesses[0].tp_offset == -54);
    }
    (void)rela_dt;
    return 0;
}

// ---------------------------------------------------------------------------
// Group: coordinates
// ---------------------------------------------------------------------------

static int tc_coords_aligned_numbers(void) {
    const std::string path = ".task-build/ct-coords-aligned.elf";
    fixture::save(path, fixture::tls());
    std::string p = path;
    Elf_parser img(p);

    // Independent recomputation of the API.md worked example.
    const int64_t tp_base = -64;
    const uint64_t st_value = 8, addend = 2, memsz = 64;
    const uint64_t expect_offset = st_value + static_cast<uint64_t>(addend);
    const int64_t expect_tp = tp_base + static_cast<int64_t>(expect_offset);
    TASK_CHECK(expect_offset == 10);
    TASK_CHECK(expect_tp == -54);
    TASK_CHECK(memsz == 64 && expect_offset < memsz);
    TASK_CHECK((static_cast<uint64_t>(tp_base) & 15) == (0x5080ULL & 15));

    std::vector<TlsInput> in{TlsInput{"one", &img, 7, true, tp_base}};
    std::vector<TlsBinding> b{TlsBinding{"one", 3, 1, "one", 3, 1}};
    TlsReport r = audit_tls(in, b);
    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 2);
    for (size_t i = 0; i < r.accesses.size(); ++i) {
        TASK_CHECK(r.accesses[i].module_id == 7);
        TASK_CHECK(r.accesses[i].tls_offset == expect_offset);
        TASK_CHECK(r.accesses[i].has_tp_offset);
        TASK_CHECK(r.accesses[i].tp_offset == expect_tp);
    }
    return 0;
}

static int tc_coords_dtpooff_owns_offset(void) {
    Builder B;
    BaseLayout L = build_base(B); // cell symbol index 1 at value 8 (unused here)
    std::vector<uint32_t> offs;
    uint32_t str = B.add_strtab(".strtab2",
                                std::vector<std::string>{"mod", "cell"}, offs);
    std::vector<Builder::SymSpec> syms;
    syms.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    syms.push_back(Builder::SymSpec{offs[0],
                                    static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(L.tdata), 0, 8}); // DTPMOD sym: value 0
    syms.push_back(Builder::SymSpec{offs[1],
                                    static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(L.tbss), 16, 8}); // DTPOFF sym: value 16
    uint32_t sym2 = B.add_symtab(".symtab2", str, syms);
    std::vector<Elf64_Rela> relas;
    relas.push_back(rela(0x5000, 1, R_X86_64_DTPMOD64, 0));  // key table sym2, sym1 "mod"
    relas.push_back(rela(0x5008, 2, R_X86_64_DTPOFF64, 4));  // sym2 "cell" + 4 => 20
    relas.push_back(rela(0x5010, 2, R_X86_64_TPOFF64, 4));
    uint32_t sec = B.add_rela(".rela.got", sym2, relas);
    const std::string path = ".task-build/ct-coords-dtoff.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{
        TlsBinding{"m", sym2, 1, "m", sym2, 1},
        TlsBinding{"m", sym2, 2, "m", sym2, 2}};
    TlsReport r = audit_tls(in, b);
    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 2);
    if (r.accesses.size() == 2) {
        TASK_CHECK(r.accesses[0].model == "GD");
        TASK_CHECK(r.accesses[0].section == sec);
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].module_id == 7);
        TASK_CHECK(r.accesses[0].tls_offset == 20); // 16 + addend 4, NOT DTPMOD value 0
        TASK_CHECK(r.accesses[0].tp_offset == -44);  // -64 + 20
        TASK_CHECK(r.accesses[1].model == "IE");
        TASK_CHECK(r.accesses[1].tls_offset == 20);
        TASK_CHECK(r.accesses[1].tp_offset == -44);
    }
    return 0;
}

static int tc_coords_template_zero_and_sizes(void) {
    Builder B;
    // Custom geometry: vaddr 0x5080, template filesz 0x10, memsz 0x40.
    Builder::Bytes tmpl(0x10, 0x5a);
    uint32_t tdata = B.add_data_section(".tdata", SHT_PROGBITS,
                                        SHF_ALLOC | SHF_WRITE | SHF_TLS, 0x5080, tmpl);
    uint32_t tbss = B.add_nobits_section(".tbss", SHF_ALLOC | SHF_WRITE | SHF_TLS,
                                         0x5090, 0x30);
    std::vector<uint32_t> offs;
    uint32_t str = B.add_strtab(".strtab",
        std::vector<std::string>{"tmpl", "edge", "last", "zero", "oob"}, offs);
    std::vector<Builder::SymSpec> syms;
    syms.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    syms.push_back(Builder::SymSpec{offs[0], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tdata), 0, 4});
    syms.push_back(Builder::SymSpec{offs[1], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tbss), 0x10, 8});
    syms.push_back(Builder::SymSpec{offs[2], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tbss), 0x38, 8});
    syms.push_back(Builder::SymSpec{offs[3], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tbss), 0x3f, 0}); // zero size => 1 byte
    syms.push_back(Builder::SymSpec{offs[4], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tbss), 0x3c, 8}); // [0x3c,0x44) out
    uint32_t sym = B.add_symtab(".symtab", str, syms);
    B.add_load(PF_R | PF_W, 0x5000, 0x100, 0x200, 1);
    B.add_tls(0x5080, 0x10, 0x40, 16);

    std::vector<Elf64_Rela> relas;
    for (uint32_t k = 1; k <= 5; ++k)
        relas.push_back(rela(0x5000 + (k - 1) * 8, k, R_X86_64_TPOFF64, 0));
    uint32_t sec = B.add_rela(".rela.got", sym, relas);
    const std::string path = ".task-build/ct-coords-template.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b;
    for (uint32_t k = 1; k <= 5; ++k)
        b.push_back(self_binding("m", sym, k));
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.accesses.size() == 4);
    uint64_t expect_off[4] = {0x00, 0x10, 0x38, 0x3f};
    int64_t expect_tp[4] = {-64, -48, -8, -1};
    for (size_t i = 0; i < r.accesses.size(); ++i) {
        TASK_CHECK(r.accesses[i].index == static_cast<uint32_t>(i));
        TASK_CHECK(r.accesses[i].tls_offset == expect_off[i]);
        TASK_CHECK(r.accesses[i].tp_offset == expect_tp[i]);
        TASK_CHECK(r.accesses[i].section == sec);
    }
    TASK_CHECK(r.diagnostics.size() == 1);
    const TlsDiagnostic *bad = find_diag(r, 4);
    TASK_CHECK(bad != nullptr && bad->code == "tls-range");
    TASK_CHECK(bad->section == sec);
    return 0;
}

static int tc_coords_negative_addend(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> relas;
    relas.push_back(rela(0x5000, 1, R_X86_64_TPOFF64, -4));  // idx0: 8-4=4 ok
    relas.push_back(rela(0x5008, 1, R_X86_64_TPOFF64, -9));  // idx1: 8-9=-1 range
    relas.push_back(rela(0x5010, 1, R_X86_64_DTPMOD64, 0));  // idx2 GD
    relas.push_back(rela(0x5018, 1, R_X86_64_DTPOFF64, -4)); // idx3 GD offset 4
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-coords-negadd.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.diagnostics.size() == 1);
    const TlsDiagnostic *bad = find_diag(r, 1);
    TASK_CHECK(bad != nullptr && bad->code == "tls-range");
    TASK_CHECK(r.accesses.size() == 2);
    if (r.accesses.size() == 2) {
        TASK_CHECK(r.accesses[0].model == "IE");
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].tls_offset == 4);
        TASK_CHECK(r.accesses[0].tp_offset == -60);
        TASK_CHECK(r.accesses[1].model == "GD");
        TASK_CHECK(r.accesses[1].index == 2);
        TASK_CHECK(r.accesses[1].tls_offset == 4);
        TASK_CHECK(r.accesses[1].tp_offset == -60);
    }
    TASK_CHECK(r.diagnostics[0].section == sec);
    return 0;
}

static int tc_coords_section_interval(void) {
    Builder B;
    // PT_TLS vaddr 0x1000; the TLS section starts at sh_addr 0x1020, so its
    // block-relative interval begins at 0x20. st_value is already a block
    // offset and must not be added to sh_addr.
    Builder::Bytes data(0x40, 0x77);
    uint32_t tdata = B.add_data_section(".tdata", SHT_PROGBITS,
                                        SHF_ALLOC | SHF_WRITE | SHF_TLS, 0x1020, data);
    std::vector<uint32_t> offs;
    uint32_t str = B.add_strtab(".strtab", std::vector<std::string>{"x", "va_style"}, offs);
    std::vector<Builder::SymSpec> syms;
    syms.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    syms.push_back(Builder::SymSpec{offs[0], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tdata), 0x20, 4});
    syms.push_back(Builder::SymSpec{offs[1], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                    static_cast<uint16_t>(tdata), 0x1020, 4});
    uint32_t sym = B.add_symtab(".symtab", str, syms);
    B.add_load(PF_R | PF_W, 0x5000, 0x100, 0x200, 1);
    B.add_tls(0x1000, 0x40, 0x100, 16);

    std::vector<Elf64_Rela> relas{
        rela(0x5000, 1, R_X86_64_TPOFF64, 0),
        rela(0x5008, 2, R_X86_64_TPOFF64, 0)};
    uint32_t sec = B.add_rela(".rela.got", sym, relas);
    const std::string path = ".task-build/ct-coords-section.elf";
    B.save(path);

    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -32}}; // -32 mod 16 == 0
    std::vector<TlsBinding> b{
        self_binding("m", sym, 1), self_binding("m", sym, 2)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.accesses.size() == 1);
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].tls_offset == 0x20); // sh_addr - p_vaddr, no double add
        TASK_CHECK(r.accesses[0].tp_offset == 0);       // -32 + 0x20
    }
    TASK_CHECK(r.diagnostics.size() == 1);
    const TlsDiagnostic *bad = find_diag(r, 1);
    TASK_CHECK(bad != nullptr && bad->code == "tls-range"); // VA-style value is not a block offset
    TASK_CHECK(bad->section == sec);
    return 0;
}

static int tc_coords_static_alignment(void) {
    // Scenario A: misaligned tp_base with p_align=16.
    {
        Builder B;
        BaseLayout L = build_base(B, 0x5080, 0x40, 16);
        std::vector<Elf64_Rela> relas{
            rela(0x5000, 1, R_X86_64_DTPMOD64, 0),
            rela(0x5008, 1, R_X86_64_DTPOFF64, 2),
            rela(0x5010, 1, R_X86_64_TPOFF64, 2)};
        B.add_rela(".rela.got", L.symtab, relas);
        const std::string path = ".task-build/ct-coords-align-a.elf";
        B.save(path);
        std::string p = path;
        Elf_parser img(p);
        std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -63}}; // -63 mod 16 = 15
        std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
        TlsReport r = audit_tls(in, b);

        bool has_static = false, has_needs = false;
        for (size_t i = 0; i < r.diagnostics.size(); ++i) {
            if (r.diagnostics[i].code == "static-layout") {
                has_static = true;
                TASK_CHECK(r.diagnostics[i].section == UINT32_MAX);
                TASK_CHECK(r.diagnostics[i].index == UINT32_MAX);
                TASK_CHECK(r.diagnostics[i].module == "m");
            }
            if (r.diagnostics[i].code == "needs-static") has_needs = true;
        }
        TASK_CHECK(has_static);
        TASK_CHECK(!has_needs); // IE is covered by static-layout, not needs-static
        TASK_CHECK(r.accesses.size() == 1); // GD only; IE suppressed
        if (r.accesses.size() == 1) {
            TASK_CHECK(r.accesses[0].model == "GD");
            TASK_CHECK(r.accesses[0].module_id == 7);
            TASK_CHECK(r.accesses[0].tls_offset == 10);
            TASK_CHECK(!r.accesses[0].has_tp_offset);
        }
    }
    // Scenario B: non-power-of-two p_align.
    {
        Builder B;
        BaseLayout L = build_base(B, 0x5080, 0x40, 6);
        std::vector<Elf64_Rela> relas{
            rela(0x5000, 1, R_X86_64_DTPMOD64, 0),
            rela(0x5008, 1, R_X86_64_DTPOFF64, 2)};
        B.add_rela(".rela.got", L.symtab, relas);
        const std::string path = ".task-build/ct-coords-align-b.elf";
        B.save(path);
        std::string p = path;
        Elf_parser img(p);
        std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
        std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
        TlsReport r = audit_tls(in, b);
        TASK_CHECK(r.diagnostics.size() == 1);
        TASK_CHECK(r.diagnostics[0].code == "static-layout");
        TASK_CHECK(r.accesses.size() == 1 && r.accesses[0].model == "GD");
        TASK_CHECK(!r.accesses[0].has_tp_offset);
    }
    // Scenario C: p_align=0 imposes no congruence; arbitrary base works.
    {
        Builder B;
        BaseLayout L = build_base(B, 0x5080, 0x40, 0);
        std::vector<Elf64_Rela> relas{
            rela(0x5000, 1, R_X86_64_DTPMOD64, 0),
            rela(0x5008, 1, R_X86_64_DTPOFF64, 2),
            rela(0x5010, 1, R_X86_64_TPOFF64, 2)};
        B.add_rela(".rela.got", L.symtab, relas);
        const std::string path = ".task-build/ct-coords-align-c.elf";
        B.save(path);
        std::string p = path;
        Elf_parser img(p);
        std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, 12345}};
        std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
        TlsReport r = audit_tls(in, b);
        TASK_CHECK(r.diagnostics.empty());
        TASK_CHECK(r.accesses.size() == 2);
        for (size_t i = 0; i < r.accesses.size(); ++i) {
            TASK_CHECK(r.accesses[i].has_tp_offset);
            TASK_CHECK(r.accesses[i].tp_offset == 12355);
        }
    }
    return 0;
}

static int tc_coords_static_overlap(void) {
    Builder A, Bb;
    BaseLayout LA = build_base(A);
    BaseLayout LB = build_base(Bb);
    std::vector<Elf64_Rela> ra{
        rela(0x5000, 1, R_X86_64_DTPMOD64, 0),
        rela(0x5008, 1, R_X86_64_DTPOFF64, 2),
        rela(0x5010, 1, R_X86_64_TPOFF64, 2)};
    std::vector<Elf64_Rela> rb{
        rela(0x5000, 1, R_X86_64_DTPMOD64, 0),
        rela(0x5008, 1, R_X86_64_DTPOFF64, 2),
        rela(0x5010, 1, R_X86_64_TPOFF64, 2)};
    A.add_rela(".rela.got", LA.symtab, ra);
    Bb.add_rela(".rela.got", LB.symtab, rb);
    const std::string pa = ".task-build/ct-coords-overlap-a.elf";
    const std::string pb = ".task-build/ct-coords-overlap-b.elf";
    A.save(pa);
    Bb.save(pb);
    std::string sa = pa, sb = pb;
    Elf_parser imgA(sa), imgB(sb);
    std::vector<TlsBinding> b{
        TlsBinding{"one", LA.symtab, 1, "one", LA.symtab, 1},
        TlsBinding{"two", LB.symtab, 1, "two", LB.symtab, 1}};

    // Overlapping intervals: one [-64,0), two [-48,16).
    {
        std::vector<TlsInput> in{
            TlsInput{"one", &imgA, 7, true, -64},
            TlsInput{"two", &imgB, 9, true, -48}};
        TlsReport r = audit_tls(in, b);
        TASK_CHECK(r.diagnostics.size() == 2);
        TASK_CHECK(r.diagnostics[0].code == "static-layout" &&
                   r.diagnostics[0].module == "one" &&
                   r.diagnostics[0].section == UINT32_MAX);
        TASK_CHECK(r.diagnostics[1].code == "static-layout" &&
                   r.diagnostics[1].module == "two" &&
                   r.diagnostics[1].index == UINT32_MAX);
        // Both GD pairs still explain module/offset without TP; IEs suppressed.
        TASK_CHECK(r.accesses.size() == 2);
        for (size_t i = 0; i < r.accesses.size(); ++i) {
            TASK_CHECK(r.accesses[i].model == "GD");
            TASK_CHECK(!r.accesses[i].has_tp_offset);
            TASK_CHECK(r.accesses[i].tls_offset == 10);
        }
    }
    // Touching (non-overlapping) intervals: two [-128,-64) vs one [-64,0).
    {
        std::vector<TlsInput> in{
            TlsInput{"one", &imgA, 7, true, -64},
            TlsInput{"two", &imgB, 9, true, -128}};
        TlsReport r = audit_tls(in, b);
        TASK_CHECK(r.diagnostics.empty());
        TASK_CHECK(r.accesses.size() == 4); // GD+IE per module
        for (size_t i = 0; i < r.accesses.size(); ++i)
            TASK_CHECK(r.accesses[i].has_tp_offset);
        // Sorted by input module order then record index: module one records
        // (GD idx0, IE idx2) then module two (GD idx0, IE idx2).
        TASK_CHECK(r.accesses[0].requester == "one" && r.accesses[0].tp_offset == -54);
        TASK_CHECK(r.accesses[1].requester == "one" && r.accesses[1].model == "IE");
        TASK_CHECK(r.accesses[2].requester == "two" && r.accesses[2].tp_offset == -118);
        TASK_CHECK(r.accesses[3].requester == "two" && r.accesses[3].model == "IE");
    }
    return 0;
}

static int tc_coords_arithmetic_overflow(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> relas{
        rela(UINT64_MAX - 8, 1, R_X86_64_DTPMOD64, 0), // region end overflows
        rela(UINT64_MAX, 1, R_X86_64_DTPOFF64, 0)};     // exactly at DTPMOD+8
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-coords-arith.elf";
    B.save(path);
    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);
    TASK_CHECK(r.accesses.empty());
    TASK_CHECK(r.diagnostics.size() == 1);
    TASK_CHECK(r.diagnostics[0].code == "arithmetic");
    TASK_CHECK(r.diagnostics[0].section == sec);
    TASK_CHECK(r.diagnostics[0].index == 0); // located at DTPMOD
    return 0;
}

// ---------------------------------------------------------------------------
// Group: diagnostics
// ---------------------------------------------------------------------------

static int tc_diag_missing_binding(void) {
    const std::string path = ".task-build/ct-diag-unresolved.elf";
    fixture::save(path, fixture::tls());
    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"one", &img, 7, true, -64}};
    std::vector<TlsBinding> b; // no explicit bindings at all
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.accesses.empty());
    TASK_CHECK(r.diagnostics.size() == 2); // GD pair at DTPMOD idx0 + IE idx2
    const TlsDiagnostic *d0 = find_diag(r, 0);
    const TlsDiagnostic *d2 = find_diag(r, 2);
    TASK_CHECK(d0 != nullptr && d0->code == "unresolved" && d0->section == 4);
    TASK_CHECK(d2 != nullptr && d2->code == "unresolved" && d2->section == 4);
    TASK_CHECK(r.diagnostics[0].module == "one");
    return 0;
}

static int tc_diag_invalid_arguments(void) {
    const std::string path = ".task-build/ct-diag-args.elf";
    fixture::save(path, fixture::tls());
    std::string p = path;
    Elf_parser img(p);

    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{
            TlsInput{"a", &img, 1, true, 0},
            TlsInput{"a", &img, 2, true, 0}};
        audit_tls(in, std::vector<TlsBinding>());
    }));
    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{
            TlsInput{"a", &img, 7, true, 0},
            TlsInput{"b", &img, 7, true, 0}};
        audit_tls(in, std::vector<TlsBinding>());
    }));
    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{TlsInput{"a", &img, 0, true, 0}};
        audit_tls(in, std::vector<TlsBinding>());
    }));
    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{TlsInput{"a", nullptr, 7, true, 0}};
        audit_tls(in, std::vector<TlsBinding>());
    }));
    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{TlsInput{"a", &img, 7, true, 0}};
        std::vector<TlsBinding> bb{
            TlsBinding{"a", 3, 1, "a", 3, 1},
            TlsBinding{"a", 3, 1, "a", 3, 1}};
        audit_tls(in, bb);
    }));
    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{TlsInput{"a", &img, 7, true, 0}};
        std::vector<TlsBinding> bb{TlsBinding{"ghost", 3, 1, "a", 3, 1}};
        audit_tls(in, bb);
    }));
    TASK_CHECK(threw_invalid_argument([&] {
        std::vector<TlsInput> in{TlsInput{"a", &img, 7, true, 0}};
        std::vector<TlsBinding> bb{TlsBinding{"a", 3, 1, "ghost", 3, 1}};
        audit_tls(in, bb);
    }));
    return 0;
}

static int tc_diag_symbol_rules(void) {
    // Rich requester module M.
    Builder M;
    Builder::Bytes tmpl(16, 0x11);
    uint32_t tdataM = M.add_data_section(".tdata", SHT_PROGBITS,
                                         SHF_ALLOC | SHF_WRITE | SHF_TLS, 0x5080, tmpl);
    uint32_t tbssM = M.add_nobits_section(".tbss", SHF_ALLOC | SHF_WRITE | SHF_TLS,
                                          0x5090, 0x30);
    uint32_t dataM = M.add_data_section(".data", SHT_PROGBITS,
                                        SHF_ALLOC | SHF_WRITE, 0x5100, Builder::Bytes(32, 0));
    std::vector<uint32_t> om;
    uint32_t strM = M.add_strtab(".strtab",
        std::vector<std::string>{"good", "obj", "tlsindata", "tlsname", "good"}, om);
    std::vector<Builder::SymSpec> sm;
    sm.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    sm.push_back(Builder::SymSpec{om[0], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(tdataM), 8, 8});                 // 1 good
    sm.push_back(Builder::SymSpec{om[1], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_OBJECT)),
                                 static_cast<uint16_t>(tdataM), 0, 1});                  // 2 object
    sm.push_back(Builder::SymSpec{om[2], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(dataM), 0, 1});                   // 3 TLS in plain .data
    sm.push_back(Builder::SymSpec{om[3], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(tdataM), 0, 8});                  // 4 tlsname
    sm.push_back(Builder::SymSpec{om[4], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(tdataM), 8, 8});                  // 5 good copy
    uint32_t symM = M.add_symtab(".symtab", strM, sm);
    M.add_load(PF_R | PF_W, 0x5000, 0x100, 0x200, 1);
    M.add_tls(0x5080, 0x10, 0x40, 16);

    std::vector<Elf64_Rela> rm{
        rela(0x5000, 99, R_X86_64_TPOFF64, 0),  // 0 bad symbol index
        rela(0x5008, 2, R_X86_64_TPOFF64, 0),   // 1 request is OBJECT
        rela(0x5010, 3, R_X86_64_TPOFF64, 0),   // 2 name mismatch
        rela(0x5018, 4, R_X86_64_TPOFF64, 0),   // 3 provider not SHF_TLS
        rela(0x5020, 5, R_X86_64_TPOFF64, 0),   // 4 provider out of range
        rela(0x5028, 0, R_X86_64_TPOFF64, 0),   // 5 zero-symbol TPOFF
        rela(0x5040, 1, R_X86_64_DTPMOD64, 5),  // 6 nonzero DTPMOD addend
        rela(0x5048, 1, R_X86_64_DTPOFF64, 0),  // 7 GD partner
        rela(0x5050, 1, R_X86_64_TPOFF64, 2)};  // 8 good IE
    uint32_t relaM = M.add_rela(".rela.got", symM, rm);
    const std::string pathM = ".task-build/ct-diag-symbol-m.elf";
    M.save(pathM);

    // Provider module P.
    Builder P;
    uint32_t tdataP = P.add_data_section(".tdata", SHT_PROGBITS,
                                         SHF_ALLOC | SHF_WRITE | SHF_TLS, 0x5080,
                                         Builder::Bytes(16, 0x22));
    uint32_t dataP = P.add_data_section(".data", SHT_PROGBITS,
                                        SHF_ALLOC | SHF_WRITE, 0x5200,
                                        Builder::Bytes(16, 0));
    std::vector<uint32_t> op;
    uint32_t strP = P.add_strtab(".strtab",
        std::vector<std::string>{"good", "othername", "tlsname", "good"}, op);
    std::vector<Builder::SymSpec> sp;
    sp.push_back(Builder::SymSpec{0, 0, SHN_UNDEF, 0, 0});
    sp.push_back(Builder::SymSpec{op[0], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(tdataP), 8, 8});   // 1 valid
    sp.push_back(Builder::SymSpec{op[1], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(tdataP), 0, 8});   // 2 othername
    sp.push_back(Builder::SymSpec{op[2], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(dataP), 0, 4});    // 3 tlsname in plain section
    sp.push_back(Builder::SymSpec{op[3], static_cast<uint8_t>(ELF64_ST_INFO(STB_GLOBAL, STT_TLS)),
                                 static_cast<uint16_t>(tdataP), 0x3c, 8});// 4 out of block
    uint32_t symP = P.add_symtab(".symtab", strP, sp);
    P.add_tls(0x5080, 0x10, 0x40, 16);
    const std::string pathP = ".task-build/ct-diag-symbol-p.elf";
    P.save(pathP);

    std::string pm = pathM, pp = pathP;
    Elf_parser imgM(pm), imgP(pp);
    std::vector<TlsInput> in{
        TlsInput{"m", &imgM, 7, true, -64},
        TlsInput{"p", &imgP, 21, true, -128}}; // non-overlapping static interval
    std::vector<TlsBinding> b{
        TlsBinding{"m", symM, 99, "p", symP, 1},
        TlsBinding{"m", symM, 2, "p", symP, 1},
        TlsBinding{"m", symM, 3, "p", symP, 2},
        TlsBinding{"m", symM, 4, "p", symP, 3},
        TlsBinding{"m", symM, 5, "p", symP, 4},
        TlsBinding{"m", symM, 1, "p", symP, 1}};
    TlsReport r = audit_tls(in, b);

    std::map<uint32_t, std::string> code_at;
    for (size_t i = 0; i < r.diagnostics.size(); ++i) {
        TASK_CHECK(r.diagnostics[i].section == relaM);
        code_at[r.diagnostics[i].index] = r.diagnostics[i].code;
    }
    TASK_CHECK(code_at[0] == "symbol"); // bad index
    TASK_CHECK(code_at[1] == "symbol"); // wrong request type
    TASK_CHECK(code_at[2] == "symbol"); // name mismatch
    TASK_CHECK(code_at[3] == "symbol"); // provider section lacks SHF_TLS
    TASK_CHECK(code_at[4] == "tls-range");
    TASK_CHECK(code_at[5] == "symbol"); // zero TPOFF
    TASK_CHECK(code_at[6] == "symbol"); // nonzero DTPMOD addend
    TASK_CHECK(r.accesses.size() == 1);
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].index == 8);
        TASK_CHECK(r.accesses[0].model == "IE");
        TASK_CHECK(r.accesses[0].provider == "p");
        TASK_CHECK(r.accesses[0].module_id == 21);
        TASK_CHECK(r.accesses[0].tls_offset == 10);
        TASK_CHECK(r.accesses[0].tp_offset == -118); // -128 + 10
    }
    return 0;
}

static int tc_diag_target_slots(void) {
    Builder B;
    BaseLayout L = build_base(B); // adds RW LOAD [0x5000,0x5200) and PT_TLS
    B.add_load(PF_R, 0x6000, 0x100, 0x100, 1);                 // read-only mapping
    B.add_load(PF_R | PF_W, 0x7000, 0x100, 0x200, 1);         // writable L2
    B.add_load(PF_R | PF_W, 0x7008, 0x100, 0x100, 1);         // overlapping writable L3
    std::vector<Elf64_Rela> relas{
        rela(0x5100, 1, R_X86_64_TPOFF64, 2),  // 0 BSS inside memsz past filesz: ok
        rela(0x6000, 1, R_X86_64_TPOFF64, 0),  // 1 read-only mapping
        rela(0x51fc, 1, R_X86_64_TPOFF64, 0),  // 2 half slot crossing L1 end
        rela(0x7010, 1, R_X86_64_TPOFF64, 0),  // 3 covered by two writable loads
        rela(0x51f8, 1, R_X86_64_DTPMOD64, 0), // 4 GD pair crosses L1 end
        rela(0x5200, 1, R_X86_64_DTPOFF64, 0)};// 5 partner
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-diag-target.elf";
    B.save(path);
    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.accesses.size() == 1);
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].target == 0x5100); // BSS destination is allowed
        TASK_CHECK(r.accesses[0].tls_offset == 10);
        TASK_CHECK(r.accesses[0].tp_offset == -54);
    }
    std::map<uint32_t, std::string> code_at;
    for (size_t i = 0; i < r.diagnostics.size(); ++i)
        code_at[r.diagnostics[i].index] = r.diagnostics[i].code;
    TASK_CHECK(r.diagnostics.size() == 4);
    TASK_CHECK(code_at[1] == "target");
    TASK_CHECK(code_at[2] == "target");
    TASK_CHECK(code_at[3] == "target");
    TASK_CHECK(code_at[4] == "target"); // GD located at DTPMOD index 4
    for (std::map<uint32_t, std::string>::iterator it = code_at.begin();
         it != code_at.end(); ++it)
        TASK_CHECK(it->second == "target");
    (void)sec;
    return 0;
}

static int tc_diag_needs_static(void) {
    Builder B;
    BaseLayout L = build_base(B);
    std::vector<Elf64_Rela> relas{
        rela(0x5000, 1, R_X86_64_DTPMOD64, 0),  // idx0 GD
        rela(0x5008, 1, R_X86_64_DTPOFF64, 2), // idx1 GD partner
        rela(0x5010, 1, R_X86_64_TPOFF64, 2)}; // idx2 IE
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-diag-needsstatic.elf";
    B.save(path);
    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsInput> in{TlsInput{"m", &img, 7, false, 0}}; // explicitly absent base
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};
    TlsReport r = audit_tls(in, b);

    // GD still publishes module_id + block offset without a TP offset.
    TASK_CHECK(r.accesses.size() == 1);
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].model == "GD");
        TASK_CHECK(r.accesses[0].section == sec);
        TASK_CHECK(r.accesses[0].index == 0);
        TASK_CHECK(r.accesses[0].module_id == 7);
        TASK_CHECK(r.accesses[0].tls_offset == 10);
        TASK_CHECK(!r.accesses[0].has_tp_offset);
        TASK_CHECK(r.accesses[0].tp_offset == 0);
    }
    // IE cannot guess a base: needs-static at the IE record itself.
    TASK_CHECK(r.diagnostics.size() == 1);
    if (r.diagnostics.size() == 1) {
        TASK_CHECK(r.diagnostics[0].code == "needs-static");
        TASK_CHECK(r.diagnostics[0].module == "m");
        TASK_CHECK(r.diagnostics[0].section == sec);
        TASK_CHECK(r.diagnostics[0].index == 2);
    }
    return 0;
}

static int tc_diag_multiple_tls(void) {
    Builder B;
    BaseLayout L = build_base(B); // already adds one PT_TLS at 0x5080
    B.add_tls(0x5800, 0x10, 0x40, 16); // a second PT_TLS: structural defect
    std::vector<Elf64_Rela> relas{
        rela(0x5000, 1, R_X86_64_TPOFF64, 0)};
    uint32_t sec = B.add_rela(".rela.got", L.symtab, relas);
    const std::string path = ".task-build/ct-diag-multitls.elf";
    B.save(path);
    std::string p = path;
    Elf_parser img(p);
    std::vector<TlsBinding> b{self_binding("m", L.symtab, 1)};

    // No supplied base: the ambiguous TLS block surfaces as record tls-range.
    {
        std::vector<TlsInput> in{TlsInput{"m", &img, 7, false, 0}};
        TlsReport r = audit_tls(in, b);
        TASK_CHECK(r.accesses.empty());
        TASK_CHECK(r.diagnostics.size() == 1);
        TASK_CHECK(r.diagnostics[0].code == "tls-range");
        TASK_CHECK(r.diagnostics[0].section == sec);
        TASK_CHECK(r.diagnostics[0].index == 0);
        TASK_CHECK(r.diagnostics[0].section != UINT32_MAX);
    }
    // A supplied base does not reclassify multiple PT_TLS as static-layout;
    // the record-level structural diagnostic is still tls-range.
    {
        std::vector<TlsInput> in{TlsInput{"m", &img, 7, true, -64}};
        TlsReport r = audit_tls(in, b);
        TASK_CHECK(r.accesses.empty());
        TASK_CHECK(r.diagnostics.size() == 1);
        TASK_CHECK(r.diagnostics[0].code == "tls-range");
        TASK_CHECK(r.diagnostics[0].index == 0);
    }
    return 0;
}

static int tc_diag_sorting_and_isolation(void) {
    // Module A (input order 0): two RELA sections; one good IE plus a bad
    // target record in the first, and a missing-pair DTPMOD in the second.
    Builder A;
    BaseLayout LA = build_base(A);
    A.add_load(PF_R, 0x6000, 0x100, 0x100, 1);
    std::vector<Elf64_Rela> ra1{
        rela(0x5000, 1, R_X86_64_TPOFF64, 2),  // 0 good IE
        rela(0x6000, 1, R_X86_64_TPOFF64, 0)}; // 1 read-only target
    uint32_t rela_a1 = A.add_rela(".rela.got", LA.symtab, ra1);
    std::vector<Elf64_Rela> ra2{
        rela(0x5300, 1, R_X86_64_DTPMOD64, 0)}; // 0 missing partner
    uint32_t rela_a2 = A.add_rela(".rela.other", LA.symtab, ra2);
    const std::string pa = ".task-build/ct-diag-sort-a.elf";
    A.save(pa);

    // Module B (input order 1): bad symbol record + invalid static alignment.
    Builder B;
    BaseLayout LB = build_base(B, 0x5080, 0x40, 6); // non-power-of-two align
    std::vector<Elf64_Rela> rb{
        rela(0x5000, 99, R_X86_64_TPOFF64, 0)};
    uint32_t rela_b = B.add_rela(".rela.got", LB.symtab, rb);
    const std::string pb = ".task-build/ct-diag-sort-b.elf";
    B.save(pb);

    std::string sa = pa, sb = pb;
    Elf_parser imgA(sa), imgB(sb);
    std::vector<TlsInput> in{
        TlsInput{"a", &imgA, 1, true, -64},
        // b's block starts at -128 (interval [-128,-64)) so it only touches
        // a's [-64,0) at the endpoint and does not overlap; b is already
        // invalid via its non-power-of-two p_align.
        TlsInput{"b", &imgB, 2, true, -128}};
    std::vector<TlsBinding> b{
        TlsBinding{"a", LA.symtab, 1, "a", LA.symtab, 1},
        TlsBinding{"b", LB.symtab, 99, "b", LB.symtab, 1}};
    TlsReport r = audit_tls(in, b);

    TASK_CHECK(r.accesses.size() == 1);
    if (r.accesses.size() == 1) {
        TASK_CHECK(r.accesses[0].requester == "a");
        TASK_CHECK(r.accesses[0].section == rela_a1);
        TASK_CHECK(r.accesses[0].index == 0);
    }
    TASK_CHECK(r.diagnostics.size() == 4);
    if (r.diagnostics.size() == 4) {
        // order: module a, section rela_a1 (idx1 target) before rela_a2 (idx0 pair)
        TASK_CHECK(r.diagnostics[0].module == "a");
        TASK_CHECK(r.diagnostics[0].code == "target");
        TASK_CHECK(r.diagnostics[0].section == rela_a1);
        TASK_CHECK(r.diagnostics[0].index == 1);
        TASK_CHECK(r.diagnostics[1].module == "a");
        TASK_CHECK(r.diagnostics[1].code == "pair");
        TASK_CHECK(r.diagnostics[1].section == rela_a2);
        TASK_CHECK(r.diagnostics[1].index == 0);
        // module b record diagnostic then module-level static-layout at UINT32_MAX
        TASK_CHECK(r.diagnostics[2].module == "b");
        TASK_CHECK(r.diagnostics[2].code == "symbol");
        TASK_CHECK(r.diagnostics[2].section == rela_b);
        TASK_CHECK(r.diagnostics[2].index == 0);
        TASK_CHECK(r.diagnostics[3].module == "b");
        TASK_CHECK(r.diagnostics[3].code == "static-layout");
        TASK_CHECK(r.diagnostics[3].section == UINT32_MAX);
        TASK_CHECK(r.diagnostics[3].index == UINT32_MAX);
    }
    (void)rela_a2;
    return 0;
}

static int tc_diag_getters_unchanged(void) {
    const std::string path = ".task-build/ct-diag-getters.elf";
    fixture::save(path, fixture::tls());
    std::string p = path;
    Elf_parser img(p);

    TASK_CHECK(img.get_file_size() == 0x900);
    std::vector<unsigned char> bytes_before(
        img.get_memory_map(), img.get_memory_map() + img.get_file_size());

    std::vector<section_t> secs_before = img.get_sections();
    std::vector<segment_t> segs_before = img.get_segments();
    std::vector<symbol_t> syms_before = img.get_symbols();
    std::vector<relocation_t> rels_before = img.get_relocations();

    // Table identities are retained by the production extraction chain.
    TASK_CHECK(secs_before.size() == 7);
    TASK_CHECK(secs_before[4].section_link == 3);  // .rela.got -> .symtab
    TASK_CHECK(secs_before[3].section_link == 2);    // .symtab -> .strtab
    TASK_CHECK(syms_before.size() == 3);
    TASK_CHECK(syms_before[1].symbol_table_section == 3);
    TASK_CHECK(syms_before[1].symbol_strtab_section == 2);
    TASK_CHECK(syms_before[1].symbol_name == "tls_cell");
    TASK_CHECK(syms_before[1].symbol_value == 8);
    TASK_CHECK(rels_before.size() == 3);
    for (uint32_t i = 0; i < rels_before.size(); ++i) {
        TASK_CHECK(rels_before[i].relocation_section_index == 4);
        TASK_CHECK(rels_before[i].relocation_record_index == i);
        TASK_CHECK(rels_before[i].relocation_symbol_table == 3);
    }

    std::vector<TlsInput> in{TlsInput{"one", &img, 7, true, -64}};
    std::vector<TlsBinding> b{TlsBinding{"one", 3, 1, "one", 3, 1}};
    TlsReport r = audit_tls(in, b);
    TASK_CHECK(r.diagnostics.empty());
    TASK_CHECK(r.accesses.size() == 2);

    // File bytes and the mmap contents are untouched.
    std::vector<unsigned char> bytes_after(
        img.get_memory_map(), img.get_memory_map() + img.get_file_size());
    TASK_CHECK(bytes_after == bytes_before);
    TASK_CHECK(file_bytes_equal(path, bytes_before));

    // Every original getter result is byte-for-byte equivalent after audit.
    std::vector<section_t> secs_after = img.get_sections();
    std::vector<segment_t> segs_after = img.get_segments();
    std::vector<symbol_t> syms_after = img.get_symbols();
    std::vector<relocation_t> rels_after = img.get_relocations();
    TASK_CHECK(secs_after.size() == secs_before.size());
    TASK_CHECK(segs_after.size() == segs_before.size());
    TASK_CHECK(syms_after.size() == syms_before.size());
    TASK_CHECK(rels_after.size() == rels_before.size());
    for (size_t i = 0; i < secs_before.size(); ++i) {
        TASK_CHECK(secs_after[i].section_index == secs_before[i].section_index);
        TASK_CHECK(secs_after[i].section_name == secs_before[i].section_name);
        TASK_CHECK(secs_after[i].section_type == secs_before[i].section_type);
        TASK_CHECK(secs_after[i].section_addr == secs_before[i].section_addr);
        TASK_CHECK(secs_after[i].section_offset == secs_before[i].section_offset);
        TASK_CHECK(secs_after[i].section_size == secs_before[i].section_size);
        TASK_CHECK(secs_after[i].section_link == secs_before[i].section_link);
    }
    for (size_t i = 0; i < segs_before.size(); ++i) {
        TASK_CHECK(segs_after[i].segment_type == segs_before[i].segment_type);
        TASK_CHECK(segs_after[i].segment_flags == segs_before[i].segment_flags);
        TASK_CHECK(segs_after[i].segment_virtaddr == segs_before[i].segment_virtaddr);
        TASK_CHECK(segs_after[i].segment_filesize == segs_before[i].segment_filesize);
        TASK_CHECK(segs_after[i].segment_memsize == segs_before[i].segment_memsize);
        TASK_CHECK(segs_after[i].segment_align == segs_before[i].segment_align);
    }
    for (size_t i = 0; i < syms_before.size(); ++i) {
        TASK_CHECK(syms_after[i].symbol_num == syms_before[i].symbol_num);
        TASK_CHECK(syms_after[i].symbol_name == syms_before[i].symbol_name);
        TASK_CHECK(syms_after[i].symbol_value == syms_before[i].symbol_value);
        TASK_CHECK(syms_after[i].symbol_size == syms_before[i].symbol_size);
        TASK_CHECK(syms_after[i].symbol_type == syms_before[i].symbol_type);
        TASK_CHECK(syms_after[i].symbol_table_section == syms_before[i].symbol_table_section);
        TASK_CHECK(syms_after[i].symbol_strtab_section == syms_before[i].symbol_strtab_section);
    }
    for (size_t i = 0; i < rels_before.size(); ++i) {
        TASK_CHECK(rels_after[i].relocation_offset == rels_before[i].relocation_offset);
        TASK_CHECK(rels_after[i].relocation_info == rels_before[i].relocation_info);
        TASK_CHECK(rels_after[i].relocation_type == rels_before[i].relocation_type);
        TASK_CHECK(rels_after[i].relocation_symbol_name == rels_before[i].relocation_symbol_name);
        TASK_CHECK(rels_after[i].relocation_section_name == rels_before[i].relocation_section_name);
        TASK_CHECK(rels_after[i].relocation_section_index == rels_before[i].relocation_section_index);
        TASK_CHECK(rels_after[i].relocation_record_index == rels_before[i].relocation_record_index);
        TASK_CHECK(rels_after[i].relocation_symbol_table == rels_before[i].relocation_symbol_table);
    }
    return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// check.h registration. The fixed driver iterates the three required groups
// and requires the total case count to match task_case_count exactly.
// ---------------------------------------------------------------------------
const struct task_case task_cases[] = {
    {"pairs", "happy_gd_ie", tc_pairs_happy},
    {"pairs", "shuffled_slot_order", tc_pairs_shuffled},
    {"pairs", "cross_rela_sections", tc_pairs_cross_sections},
    {"pairs", "duplicate_missing_orphan", tc_pairs_duplicates_and_orphans},
    {"pairs", "same_logical_cell_preserved", tc_pairs_same_cell_preserved},
    {"pairs", "mixed_provider_same_name", tc_pairs_mixed_named_modules},

    {"coordinates", "aligned_api_example", tc_coords_aligned_numbers},
    {"coordinates", "dtpoff_owns_block_offset", tc_coords_dtpooff_owns_offset},
    {"coordinates", "template_and_zero_region", tc_coords_template_zero_and_sizes},
    {"coordinates", "negative_addend", tc_coords_negative_addend},
    {"coordinates", "section_interval_subtraction", tc_coords_section_interval},
    {"coordinates", "static_alignment", tc_coords_static_alignment},
    {"coordinates", "static_block_overlap", tc_coords_static_overlap},
    {"coordinates", "arithmetic_overflow", tc_coords_arithmetic_overflow},

    {"diagnostics", "missing_binding_unresolved", tc_diag_missing_binding},
    {"diagnostics", "invalid_arguments_throw", tc_diag_invalid_arguments},
    {"diagnostics", "symbol_rules", tc_diag_symbol_rules},
    {"diagnostics", "target_slot_coverage", tc_diag_target_slots},
    {"diagnostics", "needs_static_absent_base", tc_diag_needs_static},
    {"diagnostics", "multiple_pt_tls", tc_diag_multiple_tls},
    {"diagnostics", "sorting_and_isolation", tc_diag_sorting_and_isolation},
    {"diagnostics", "getters_and_file_unchanged", tc_diag_getters_unchanged},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
