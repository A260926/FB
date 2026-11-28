/*
  Contract tests for the AADWARF64 2026Q3 AArch64
  return-address signing state (CFI opcodes 0x2b, 0x2c, 0x2d).

  The test synthesizes ELF objects with .debug_frame or
  .eh_frame sections entirely in C (no machine code), opens
  them with libdwarf, and checks the signing state together
  with the ordinary CFA/register row model.

  There is no main(): task_support/driver.c drives the cases.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>

#include "libdwarf.h"
#include "dwarf.h"
#include "../task_support/check.h"

#define OP_SET_RA_STATE       0x2b
#define OP_TOGGLE_RA_STATE_PC 0x2c
#define OP_TOGGLE_RA_STATE_SP 0x2d
#define OP_REMEMBER           0x0a
#define OP_RESTORE            0x0b
#define OP_DEF_CFA            0x0c
#define OP_DEF_CFA_OFFSET     0x0e
#define OP_NOP                0x00
#define MACH_AARCH64          183
#define MACH_X86_64           62

#define MAX_FDES 4

struct fde_spec {
    Dwarf_Addr loc;
    Dwarf_Addr range;
    const unsigned char *instr;
    size_t instr_n;
};

struct frame_spec {
    int machine;
    int is_eh;
    const char *cie_aug;
    unsigned char eh_r_encoding;
    unsigned char eh_l_encoding;
    Dwarf_Addr eh_personality;
    Dwarf_Unsigned code_align;
    Dwarf_Signed data_align;
    unsigned ra_reg;
    const unsigned char *cie_instr;
    size_t cie_instr_n;
    struct fde_spec fdes[MAX_FDES];
    int nfde;
};

static size_t
put_uleb(unsigned char *p, Dwarf_Unsigned v)
{
    size_t n = 0;

    do {
        unsigned char b = (unsigned char)(v & 0x7f);
        v >>= 7;
        if (v) {
            b |= 0x80;
        }
        p[n++] = b;
    } while (v);
    return n;
}

static size_t
put_sleb(unsigned char *p, Dwarf_Signed v)
{
    size_t n = 0;
    int more = 1;

    while (more) {
        unsigned char b = (unsigned char)(v & 0x7f);
        int signbit = (b & 0x40) != 0;

        v >>= 6; /* arithmetic shift on signed type */
        v >>= 1;
        if ((v == 0 && !signbit) || (v == -1 && signbit)) {
            more = 0;
        } else {
            b |= 0x80;
        }
        p[n++] = b;
    }
    return n;
}

static void
put64(unsigned char *p, uint64_t v)
{
    unsigned i;

    for (i = 0; i < 8; ++i) {
        p[i] = (unsigned char)(v >> (8 * i));
    }
}

static void
put32(unsigned char *p, uint32_t v)
{
    unsigned i;

    for (i = 0; i < 4; ++i) {
        p[i] = (unsigned char)(v >> (8 * i));
    }
}

static void
put16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

/*  Builds a little-endian ELF64 relocatable object holding one
    frame section.  Writes a fresh temp file and returns its
    malloc'd path (caller frees), or NULL on failure. */
static char *
build_elf(const struct frame_spec *spec)
{
    static unsigned char b[16384];
    const char *frame_name =
        spec->is_eh ? ".eh_frame" : ".debug_frame";
    char names[64];
    size_t names_len;
    unsigned frame_base = 128;
    unsigned cur = frame_base;
    unsigned cie_start;
    unsigned body_start;
    unsigned fde_start[MAX_FDES];
    unsigned shoff;
    const char *tmpdir = getenv("TMPDIR");
    static unsigned temp_serial;
    char tmpl[256];
    FILE *fp = 0;
    char *path = 0;
    int i;

    memset(b, 0, sizeof(b));
    /*  "\0.shstrtab\0<frame>\0" built without NUL bytes in a
        printf format. */
    names[0] = '\0';
    memcpy(names + 1, ".shstrtab", 9);
    names[10] = '\0';
    memcpy(names + 11, frame_name, strlen(frame_name) + 1);
    names_len = 12 + strlen(frame_name);
    memcpy(b + 64, names, names_len);

    /* CIE */
    cie_start = cur;
    cur += 4; /* length, backpatched */
    body_start = cur;
    put32(b + cur, spec->is_eh ? 0u : 0xffffffffu);
    cur += 4;
    b[cur++] = spec->is_eh ? 1 : 3; /* version */
    memcpy(b + cur, spec->cie_aug, strlen(spec->cie_aug) + 1);
    cur += strlen(spec->cie_aug) + 1;
    cur += (unsigned)put_uleb(b + cur, spec->code_align);
    cur += (unsigned)put_sleb(b + cur, spec->data_align);
    b[cur++] = (unsigned char)spec->ra_reg;
    if (spec->is_eh && spec->cie_aug[0] == 'z') {
        unsigned char aug[32];
        size_t aug_n = 0;
        const char *c;

        /*  Emitted in augmentation-string order, except B which
            carries no data.  P is encoded as an absolute
            pointer, R and L each as one encoding byte. */
        for (c = spec->cie_aug; *c; ++c) {
            if (*c == 'R') {
                aug[aug_n++] = spec->eh_r_encoding;
            } else if (*c == 'L') {
                aug[aug_n++] = spec->eh_l_encoding;
            } else if (*c == 'P') {
                aug[aug_n++] = 0x00; /* DW_EH_PE_absptr */
                put64(aug + aug_n, spec->eh_personality);
                aug_n += 8;
            }
        }
        cur += (unsigned)put_uleb(b + cur, aug_n);
        memcpy(b + cur, aug, aug_n);
        cur += (unsigned)aug_n;
    }
    memcpy(b + cur, spec->cie_instr, spec->cie_instr_n);
    cur += (unsigned)spec->cie_instr_n;
    /*  Pad the CIE to at least a 44-byte record so tiny
        synthetic sections clear libdwarf's minimum-record
        heuristic, then keep the record 4-byte aligned. */
    while ((cur - cie_start) < 44) {
        b[cur++] = OP_NOP;
    }
    while ((cur - cie_start) % 4) {
        b[cur++] = OP_NOP;
    }
    put32(b + cie_start, cur - body_start);

    /* FDEs */
    for (i = 0; i < spec->nfde; ++i) {
        const struct fde_spec *f = &spec->fdes[i];

        fde_start[i] = cur;
        cur += 4;
        body_start = cur;
        if (spec->is_eh) {
            /*  GNU eh_frame: distance from the CIE pointer
                field back to the CIE length field. */
            put32(b + cur, cur - cie_start);
        } else {
            put32(b + cur, cie_start - frame_base);
        }
        cur += 4;
        put64(b + cur, f->loc);
        cur += 8;
        put64(b + cur, f->range);
        cur += 8;
        if (spec->is_eh && spec->cie_aug[0] == 'z') {
            b[cur++] = 0; /* FDE augmentation data length */
        }
        memcpy(b + cur, f->instr, f->instr_n);
        cur += (unsigned)f->instr_n;
        while ((cur - fde_start[i]) % 4) {
            b[cur++] = OP_NOP;
        }
        put32(b + fde_start[i], cur - body_start);
    }

    /* ELF header */
    memcpy(b, "\177ELF\2\1\1", 7);
    put16(b + 16, 1);                 /* ET_REL */
    put16(b + 18, (uint16_t)spec->machine);
    put32(b + 20, 1);                 /* e_version */
    put16(b + 52, 64);                /* e_ehsize */
    put16(b + 58, 64);                /* e_shentsize */
    put16(b + 60, 3);                 /* e_shnum */
    put16(b + 62, 1);                 /* e_shstrndx */

    shoff = (cur + 7u) & ~7u;
    put64(b + 40, shoff);
    /* null section 0 is already zero */
    /* section 1: .shstrtab */
    put32(b + shoff + 64 + 0, 1);     /* sh_name */
    put32(b + shoff + 64 + 4, 3);     /* SHT_STRTAB */
    put64(b + shoff + 64 + 24, 64);   /* sh_offset */
    put64(b + shoff + 64 + 32, names_len);
    /* section 2: frame */
    put32(b + shoff + 128 + 0, 11);   /* sh_name */
    put32(b + shoff + 128 + 4, 1);    /* SHT_PROGBITS */
    put64(b + shoff + 128 + 24, frame_base);
    put64(b + shoff + 128 + 32, cur - frame_base);
    put64(b + shoff + 128 + 48, 8);   /* sh_addralign */

    if (!tmpdir || !*tmpdir) {
        tmpdir = "/tmp";
    }
    /*  The sandbox blocks mkstemp(); a process/serial-unique
        name created with fopen() is sufficient here. */
    snprintf(tmpl, sizeof(tmpl), "%s/ra_state_%ld_%u.elf",
        tmpdir, (long)getpid(), ++temp_serial);
    fp = fopen(tmpl, "wb");
    if (!fp) {
        return 0;
    }
    if (fwrite(b, 1, shoff + 192, fp) != shoff + 192) {
        fclose(fp);
        unlink(tmpl);
        return 0;
    }
    if (fclose(fp)) {
        unlink(tmpl);
        return 0;
    }
    path = strdup(tmpl);
    /*  The file must remain on disk until close_object():
        libdwarf opens it by path. */
    return path;
}

struct opened {
    char *path;
    Dwarf_Debug dbg;
    Dwarf_Cie *cies;
    Dwarf_Fde *fdes;
    Dwarf_Signed ncie;
    Dwarf_Signed nfde;
    int is_eh;
};

static int
open_object(const struct frame_spec *spec, struct opened *o)
{
    Dwarf_Error err = 0;
    int r;

    memset(o, 0, sizeof(*o));
    o->is_eh = spec->is_eh;
    o->path = build_elf(spec);
    if (!o->path) {
        return 1;
    }
    r = dwarf_init_path(o->path, 0, 0, DW_GROUPNUMBER_ANY,
        0, 0, &o->dbg, &err);
    if (r != DW_DLV_OK) {
        unlink(o->path);
        free(o->path);
        o->path = 0;
        return 1;
    }
    if (o->is_eh) {
        r = dwarf_get_fde_list_eh(o->dbg, &o->cies, &o->ncie,
            &o->fdes, &o->nfde, &err);
    } else {
        r = dwarf_get_fde_list(o->dbg, &o->cies, &o->ncie,
            &o->fdes, &o->nfde, &err);
    }
    if (r != DW_DLV_OK) {
        dwarf_finish(o->dbg);
        unlink(o->path);
        free(o->path);
        o->path = 0;
        return 1;
    }
    return 0;
}

static void
close_object(struct opened *o)
{
    dwarf_dealloc_fde_cie_list(o->dbg, o->cies, o->ncie,
        o->fdes, o->nfde);
    dwarf_finish(o->dbg);
    if (o->path) {
        unlink(o->path);
        free(o->path);
        o->path = 0;
    }
}

static int
query_ra(struct opened *o, unsigned fde_index, Dwarf_Addr pc,
    Dwarf_Ra_State *ra, Dwarf_Addr *row_pc,
    Dwarf_Bool *more, Dwarf_Addr *next_pc)
{
    Dwarf_Error err = 0;
    Dwarf_Fde fde = 0;
    int r;

    r = dwarf_get_fde_n(o->fdes, fde_index, &fde, &err);
    if (r != DW_DLV_OK) {
        return r;
    }
    return dwarf_get_fde_ra_state(fde, pc, ra,
        row_pc, more, next_pc, &err);
}

static int
query_cfa(struct opened *o, unsigned fde_index, Dwarf_Addr pc,
    Dwarf_Unsigned *regnum, Dwarf_Signed *offset,
    Dwarf_Addr *row_pc, Dwarf_Bool *more, Dwarf_Addr *next_pc)
{
    Dwarf_Error err = 0;
    Dwarf_Fde fde = 0;
    Dwarf_Small value_type = 0;
    Dwarf_Unsigned relevant = 0;
    Dwarf_Block block;
    int r;

    r = dwarf_get_fde_n(o->fdes, fde_index, &fde, &err);
    if (r != DW_DLV_OK) {
        return r;
    }
    memset(&block, 0, sizeof(block));
    return dwarf_get_fde_info_for_cfa_reg3_c(fde, pc,
        &value_type, &relevant, regnum, offset, &block,
        row_pc, more, next_pc, &err);
}

/*  The whole-row table must hold the full ABI register count;
    the interpreter indexes every register column even though
    the public call clamps the copied output size. */
#define ALL_REGS_N DW_FRAME_LAST_REG_NUM

/*  Single-register row query (a non-CFA column), exercising
    the same cached interpreter through another public entry. */
static int
query_reg(struct opened *o, unsigned fde_index,
    Dwarf_Half column, Dwarf_Addr pc, Dwarf_Addr *row_pc)
{
    Dwarf_Error err = 0;
    Dwarf_Fde fde = 0;
    Dwarf_Small value_type = 0;
    Dwarf_Unsigned relevant = 0, regnum = 0;
    Dwarf_Signed offset = 0;
    Dwarf_Block block;
    int r;

    memset(&block, 0, sizeof(block));
    r = dwarf_get_fde_n(o->fdes, fde_index, &fde, &err);
    if (r != DW_DLV_OK) {
        return r;
    }
    return dwarf_get_fde_info_for_reg3_c(fde, column, pc,
        &value_type, &relevant, &regnum, &offset, &block,
        row_pc, 0, 0, &err);
}

/*  Exercises the whole-row query (dwarf_get_fde_info_for_all_regs3_b)
    and returns the CFA offset seen in that row. */
static int
query_all_regs(struct opened *o, unsigned fde_index, Dwarf_Addr pc,
    Dwarf_Signed *cfa_offset, Dwarf_Addr *row_pc)
{
    static Dwarf_Regtable_Entry3 rules[ALL_REGS_N];
    Dwarf_Regtable3 table;
    Dwarf_Error err = 0;
    Dwarf_Fde fde = 0;
    int r;

    memset(rules, 0, sizeof(rules));
    memset(&table, 0, sizeof(table));
    table.rt3_reg_table_size = ALL_REGS_N;
    table.rt3_rules = rules;
    r = dwarf_get_fde_n(o->fdes, fde_index, &fde, &err);
    if (r != DW_DLV_OK) {
        return r;
    }
    r = dwarf_get_fde_info_for_all_regs3_b(fde, pc, &table,
        row_pc, 0, 0, &err);
    if (r == DW_DLV_OK && cfa_offset) {
        *cfa_offset = (Dwarf_Signed)
            table.rt3_cfa_rule.dw_offset;
    }
    return r;
}

/*  Rows: row boundaries, row_pc/has_more_rows/subsequent_pc,
    interleaved CFA queries, reverse queries. */
static int
run_rows_boundaries(void)
{
    /*  0x2d; offset(r30); advance +16; def_cfa_offset 32;
        advance +16; 0x2d; advance +16; nop */
    static const unsigned char cie_instr[] = {
        OP_DEF_CFA, 31, 16
    };
    static const unsigned char fde_instr[] = {
        OP_TOGGLE_RA_STATE_SP,       /* 0 -> 1 */
        0x9e, 4,                    /* DW_CFA_offset r30, -32 */
        0x44,                        /* advance 4*4 = 16 */
        OP_DEF_CFA_OFFSET, 32,
        0x44,                        /* +16 */
        OP_TOGGLE_RA_STATE_SP,       /* 1 -> 0 */
        0x44,                        /* +16 */
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    Dwarf_Unsigned regnum = 0;
    Dwarf_Signed offset = 0;
    Dwarf_Signed allreg_offset = 0;
    Dwarf_Addr allreg_row = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = cie_instr;
    spec.cie_instr_n = sizeof(cie_instr);
    spec.nfde = 1;
    spec.fdes[0].loc = 0x2000;
    spec.fdes[0].range = 0x40;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);

    r = query_ra(&o, 0, 0x2000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(ra.ra_signing_pc == 0);
    TASK_CHECK(ra.ra_b_key == 0);
    TASK_CHECK(row_pc == 0x2000);
    TASK_CHECK(more == 1);
    TASK_CHECK(next_pc == 0x2010);

    /* same row, different pc inside the row */
    r = query_ra(&o, 0, 0x200f, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(row_pc == 0x2000);
    TASK_CHECK(ra.ra_state == 1);

    /* interleave the ordinary CFA query at the second row */
    r = query_cfa(&o, 0, 0x2010, &regnum, &offset,
        &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(regnum == 31);
    TASK_CHECK(offset == 32);
    TASK_CHECK(row_pc == 0x2010);
    /* the RA state must survive the interleaved query */
    r = query_ra(&o, 0, 0x2010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(row_pc == 0x2010);
    TASK_CHECK(next_pc == 0x2020);

    /* interleave a whole-row (all registers) query; it borrows
        its own regtable and must not disturb the cached RA row */
    r = query_all_regs(&o, 0, 0x2010, &allreg_offset,
        &allreg_row);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(allreg_row == 0x2010);
    TASK_CHECK(allreg_offset == 32);
    /* the RA state and its row are still intact afterwards */
    r = query_ra(&o, 0, 0x2010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(row_pc == 0x2010);

    /* interleave a single ordinary-register (r30) row query.
        The offset rule installed in the 0x2000 row persists,
        while the covering row at pc 0x2010 starts at 0x2010. */
    {
        Dwarf_Addr reg_row = 0;

        r = query_reg(&o, 0, 30, 0x2010, &reg_row);
        TASK_CHECK(r == DW_DLV_OK);
        TASK_CHECK(reg_row == 0x2010);
    }
    /* RA state again unchanged after the register query */
    r = query_ra(&o, 0, 0x2010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);

    /* reverse-order query back to the first row */
    r = query_ra(&o, 0, 0x2005, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(row_pc == 0x2000);

    /* third row: toggle returned the state to unsigned */
    r = query_ra(&o, 0, 0x2020, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 0);
    TASK_CHECK(next_pc == 0x2030);

    /* last row, no more rows follow */
    r = query_ra(&o, 0, 0x203f, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(row_pc == 0x2030);
    TASK_CHECK(ra.ra_state == 0);
    TASK_CHECK(more == 0);
    TASK_CHECK(next_pc == 0);

    /* outside the FDE range is an ordinary frame error */
    r = query_ra(&o, 0, 0x2040, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_ERROR);

    close_object(&o);
    return 0;
}

/*  Rows: several FDEs sharing one CIE whose initial
    instructions establish a signing state of 1. */
static int
run_rows_shared_cie(void)
{
    static const unsigned char cie_instr[] = {
        OP_DEF_CFA, 31, 16,
        OP_TOGGLE_RA_STATE_SP        /* initial state 0 -> 1 */
    };
    static const unsigned char fde1_instr[] = {
        0x44,                        /* +16 */
        OP_TOGGLE_RA_STATE_SP,       /* 1 -> 0 */
        OP_NOP
    };
    static const unsigned char fde2_instr[] = {
        0x44,                        /* +16 -> 0x5010 */
        OP_TOGGLE_RA_STATE_PC,       /* 1 -> 2, sign at 0x5010 */
        0x44,                        /* +16 -> 0x5020, no toggle */
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = cie_instr;
    spec.cie_instr_n = sizeof(cie_instr);
    spec.nfde = 2;
    spec.fdes[0].loc = 0x4000;
    spec.fdes[0].range = 0x40;
    spec.fdes[0].instr = fde1_instr;
    spec.fdes[0].instr_n = sizeof(fde1_instr);
    spec.fdes[1].loc = 0x5000;
    spec.fdes[1].range = 0x40;
    spec.fdes[1].instr = fde2_instr;
    spec.fdes[1].instr_n = sizeof(fde2_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    TASK_CHECK(o.nfde == 2);
    TASK_CHECK(o.ncie == 1);

    /* both FDEs inherit the CIE initial state of 1 */
    r = query_ra(&o, 0, 0x4000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    r = query_ra(&o, 1, 0x5000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);

    /* FDE-local instructions then diverge independently */
    r = query_ra(&o, 0, 0x4010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 0);
    r = query_ra(&o, 1, 0x5010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 2);
    TASK_CHECK(ra.ra_signing_pc == 0x5010);

    /* advancing to the next row without another toggle keeps
        the original signing location; it must not become the
        queried pc or the new row pc */
    r = query_ra(&o, 1, 0x5025, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(row_pc == 0x5020);
    TASK_CHECK(ra.ra_state == 2);
    TASK_CHECK(ra.ra_signing_pc == 0x5010);

    /* re-query FDE 1: its state must not have leaked from FDE 2 */
    r = query_ra(&o, 0, 0x4010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 0);

    close_object(&o);
    return 0;
}

/*  State: toggles, explicit set with positive and negative
    factored offsets, signing pc captured on entry to state 2. */
static int
run_state_toggles_set(void)
{
    /*  set(2,+3); advance +16; set(2,-2); advance +16;
        set(1,0); toggle-pc(->2); advance +16;
        toggle-pc(->0); toggle-sp(->1) */
    static const unsigned char fde_instr[] = {
        OP_SET_RA_STATE, 2, 3,
        0x44,
        OP_SET_RA_STATE, 2, 0x7e,       /* sleb -2 */
        0x44,
        OP_SET_RA_STATE, 1, 0,
        OP_TOGGLE_RA_STATE_PC,
        0x44,
        OP_TOGGLE_RA_STATE_PC,
        OP_TOGGLE_RA_STATE_SP,
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0x3000;
    spec.fdes[0].range = 0x40;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);

    /* row 0x3000: set(2,+3) -> 0x3000 + 3*4 */
    r = query_ra(&o, 0, 0x3000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 2);
    TASK_CHECK(ra.ra_signing_pc == 0x300c);

    /* row 0x3010: set(2,-2) -> 0x3010 - 2*4 = 0x3008, the
        negative factored offset lowers the signing pc */
    r = query_ra(&o, 0, 0x3010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 2);
    TASK_CHECK(ra.ra_signing_pc == 0x3008);

    /* row 0x3020: set(1,0) then toggle-pc re-enters state 2 and
        records the current location as the signing pc */
    r = query_ra(&o, 0, 0x3020, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 2);
    TASK_CHECK(ra.ra_signing_pc == 0x3020);

    /* row 0x3030: toggle back to 0 (signing pc cleared), then
        toggle-sp to state 1 (no signing pc) */
    r = query_ra(&o, 0, 0x3030, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(ra.ra_signing_pc == 0);
    close_object(&o);
    return 0;
}

/*  State: nested remember/restore save and restore the RA
    state without rewinding the code location. */
static int
run_state_remember_restore(void)
{
    static const unsigned char fde_instr[] = {
        OP_TOGGLE_RA_STATE_SP,        /* state 1 */
        OP_REMEMBER,                  /* push {state 1} */
        0x44,                         /* +16 -> 0x6010 */
        OP_TOGGLE_RA_STATE_PC,        /* state 2, pc 0x6010 */
        OP_REMEMBER,                  /* push {state 2} */
        OP_SET_RA_STATE, 0, 0,        /* state 0 */
        OP_RESTORE,                   /* pop -> state 2 */
        0x44,                         /* +16 -> 0x6020 */
        OP_RESTORE,                   /* pop -> state 1 */
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0x6000;
    spec.fdes[0].range = 0x40;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);

    /* first row: the SP toggle established state 1 */
    r = query_ra(&o, 0, 0x6000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(row_pc == 0x6000);
    TASK_CHECK(ra.ra_state == 1);

    /* second row: set-to-0 followed by a restore must bring
        back the remembered state 2 (with its signing pc), not
        the state 0 that the explicit set installed */
    r = query_ra(&o, 0, 0x6010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(row_pc == 0x6010);
    TASK_CHECK(ra.ra_state == 2);
    TASK_CHECK(ra.ra_signing_pc == 0x6010);

    /* third row: the LIFO restore of the first remembered row
        returns state 1; the code location is still 0x6020 and
        is not rewound by the restore */
    r = query_ra(&o, 0, 0x6020, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(row_pc == 0x6020);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(ra.ra_signing_pc == 0);
    close_object(&o);
    return 0;
}

/*  State: the B marker selects the B key in both section
    kinds; the eh_frame B consumes no augmentation data so the
    R field and FDE header stay aligned. */
static int
run_state_b_key(void)
{
    static const unsigned char fde_instr[] = {
        OP_TOGGLE_RA_STATE_SP, OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    Dwarf_Unsigned regnum = 0;
    Dwarf_Signed offset = 0;
    int r;

    /* .debug_frame with a plain "B" augmentation */
    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.is_eh = 0;
    spec.cie_aug = "B";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0x7000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = query_ra(&o, 0, 0x7000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(ra.ra_b_key == 1);
    close_object(&o);

    /* .eh_frame with "zBR": B takes no data, R is the single
        augmentation byte and the FDE initial location must
        still decode correctly. */
    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.is_eh = 1;
    spec.cie_aug = "zBR";
    spec.eh_r_encoding = 0x00; /* DW_EH_PE_absptr */
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0x8000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = query_ra(&o, 0, 0x8000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_b_key == 1);
    TASK_CHECK(row_pc == 0x8000);
    /* the ordinary CFA query works, proving the fields aligned */
    r = query_cfa(&o, 0, 0x8000, &regnum, &offset,
        &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    close_object(&o);

    /* .eh_frame with only "zR": no B marker means the A key */
    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.is_eh = 1;
    spec.cie_aug = "zR";
    spec.eh_r_encoding = 0x00;
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0x9000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = query_ra(&o, 0, 0x9000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_b_key == 0);
    close_object(&o);
    return 0;
}

/*  State: in .eh_frame a B placed among the data-carrying
    P/L/R letters consumes no augmentation data, so all the
    other fields (and the FDE initial location) stay aligned. */
static int
run_state_eh_aug_align(void)
{
    static const unsigned char cie_instr[] = {
        OP_DEF_CFA, 31, 16
    };
    static const unsigned char fde_instr[] = {
        OP_TOGGLE_RA_STATE_SP,
        0x44,
        OP_DEF_CFA_OFFSET, 48,
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    Dwarf_Unsigned regnum = 0;
    Dwarf_Signed offset = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.is_eh = 1;
    /*  B sits between P, L and R. */
    spec.cie_aug = "zPBLR";
    spec.eh_r_encoding = 0x00;  /* DW_EH_PE_absptr */
    spec.eh_l_encoding = 0x00;
    spec.eh_personality = 0xdeadbeef;
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = cie_instr;
    spec.cie_instr_n = sizeof(cie_instr);
    spec.nfde = 1;
    spec.fdes[0].loc = 0xd000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);

    r = query_ra(&o, 0, 0xd000, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    TASK_CHECK(ra.ra_b_key == 1);
    /*  Correct FDE initial-location decode proves the
        augmentation fields did not shift. */
    TASK_CHECK(row_pc == 0xd000);

    /*  ordinary CFA rule in the second row still reads exactly */
    r = query_cfa(&o, 0, 0xd010, &regnum, &offset,
        &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(regnum == 31);
    TASK_CHECK(offset == 48);
    TASK_CHECK(row_pc == 0xd010);

    /*  the signing state carries into the second row too */
    r = query_ra(&o, 0, 0xd010, &ra, &row_pc, &more, &next_pc);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(ra.ra_state == 1);
    close_object(&o);
    return 0;
}

/*  State: non-AArch64 objects keep the historical meaning of
    0x2d and do not expose the signing interface. */
static int
run_state_non_aarch64(void)
{
    static const unsigned char fde_instr[] = {
        OP_TOGGLE_RA_STATE_SP, OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    Dwarf_Error err = 0;
    Dwarf_Small *bytes = 0;
    Dwarf_Unsigned len = 0, count = 0;
    Dwarf_Frame_Instr_Head head = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_X86_64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 16;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0xa000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);

    /* the new query simply does not apply */
    r = dwarf_get_fde_ra_state(o.fdes[0], 0xa000, &ra,
        &row_pc, &more, &next_pc, &err);
    TASK_CHECK(r == DW_DLV_NO_ENTRY);

    /* 0x2d remains GNU_window_save: expansion succeeds */
    r = dwarf_get_fde_instr_bytes(o.fdes[0], &bytes, &len, &err);
    TASK_CHECK(r == DW_DLV_OK);
    r = dwarf_expand_frame_instructions(o.cies[0], bytes, len,
        &head, &count, &err);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(count >= 1);
    if (head) {
        dwarf_dealloc_frame_instr_head(head);
    }
    close_object(&o);
    return 0;
}

/*  Decode: all three opcodes expand, with the set operands raw
    and the following ordinary instruction still accurate. */
static int
run_decode_three_opcodes(void)
{
    static const unsigned char fde_instr[] = {
        OP_SET_RA_STATE, 2, 0x7b,        /* state 2, sleb -5 */
        OP_TOGGLE_RA_STATE_PC,
        OP_TOGGLE_RA_STATE_SP,
        OP_DEF_CFA_OFFSET, 32,
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Error err = 0;
    Dwarf_Small *bytes = 0;
    Dwarf_Unsigned len = 0, count = 0;
    Dwarf_Frame_Instr_Head head = 0;
    Dwarf_Unsigned off = 0, u0 = 0, u1 = 0, u2 = 0, caf = 0;
    Dwarf_Signed s0 = 0, s1 = 0, daf = 0;
    Dwarf_Small op = 0;
    const char *fields = 0;
    Dwarf_Block block;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0xb000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);

    r = dwarf_get_fde_instr_bytes(o.fdes[0], &bytes, &len, &err);
    TASK_CHECK(r == DW_DLV_OK);
    r = dwarf_expand_frame_instructions(o.cies[0], bytes, len,
        &head, &count, &err);
    TASK_CHECK(r == DW_DLV_OK);
    /* set, toggle-pc, toggle-sp, def_cfa_offset, nop = 5 */
    TASK_CHECK(count == 5);

    memset(&block, 0, sizeof(block));
    r = dwarf_get_frame_instruction_a(head, 0, &off, &op,
        &fields, &u0, &u1, &u2, &s0, &s1,
        &caf, &daf, &block, &err);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(op == OP_SET_RA_STATE);
    TASK_CHECK(strcmp(fields, "us") == 0);
    TASK_CHECK(u0 == 2);
    /* raw operand, not multiplied by the code alignment factor */
    TASK_CHECK(s0 == -5);

    r = dwarf_get_frame_instruction_a(head, 1, &off, &op,
        &fields, &u0, &u1, &u2, &s0, &s1,
        &caf, &daf, &block, &err);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(op == OP_TOGGLE_RA_STATE_PC);
    TASK_CHECK(fields[0] == 0);

    r = dwarf_get_frame_instruction_a(head, 2, &off, &op,
        &fields, &u0, &u1, &u2, &s0, &s1,
        &caf, &daf, &block, &err);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(op == OP_TOGGLE_RA_STATE_SP);
    TASK_CHECK(fields[0] == 0);

    /* ordinary instruction after the new opcodes: exact offset */
    r = dwarf_get_frame_instruction_a(head, 3, &off, &op,
        &fields, &u0, &u1, &u2, &s0, &s1,
        &caf, &daf, &block, &err);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(op == OP_DEF_CFA_OFFSET);
    TASK_CHECK(strcmp(fields, "u") == 0);
    TASK_CHECK(u0 == 32);
    /* set(3 bytes) + toggle-pc(1) + toggle-sp(1) = 5 */
    TASK_CHECK(off == 5);

    r = dwarf_get_frame_instruction_a(head, 4, &off, &op,
        &fields, &u0, &u1, &u2, &s0, &s1,
        &caf, &daf, &block, &err);
    TASK_CHECK(r == DW_DLV_OK);
    TASK_CHECK(op == OP_NOP);
    TASK_CHECK(off == 7);

    dwarf_dealloc_frame_instr_head(head);
    close_object(&o);
    return 0;
}

/*  Decode: error paths reuse the ordinary frame errors. */
static int
run_decode_errors(void)
{
    /* truncated SLEB: set state with a ULEB but no SLEB bytes */
    static const unsigned char trunc_instr[] = {
        OP_SET_RA_STATE, 2
    };
    /* reserved state value 3 */
    static const unsigned char badstate_instr[] = {
        OP_SET_RA_STATE, 3, 0
    };
    static const unsigned char toggle_pc_instr[] = {
        OP_TOGGLE_RA_STATE_PC
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Error err = 0;
    Dwarf_Frame_Instr_Head head = 0;
    Dwarf_Unsigned count = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0xc000;
    spec.fdes[0].range = 0x20;

    spec.fdes[0].instr = trunc_instr;
    spec.fdes[0].instr_n = sizeof(trunc_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = dwarf_expand_frame_instructions(o.cies[0],
        (Dwarf_Small *)trunc_instr, sizeof(trunc_instr),
        &head, &count, &err);
    TASK_CHECK(r == DW_DLV_ERROR);
    if (err) {
        dwarf_dealloc_error(o.dbg, err);
        err = 0;
    }
    close_object(&o);

    spec.fdes[0].instr = badstate_instr;
    spec.fdes[0].instr_n = sizeof(badstate_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = dwarf_expand_frame_instructions(o.cies[0],
        (Dwarf_Small *)badstate_instr, sizeof(badstate_instr),
        &head, &count, &err);
    TASK_CHECK(r == DW_DLV_ERROR);
    if (err) {
        dwarf_dealloc_error(o.dbg, err);
        err = 0;
    }
    close_object(&o);

    /* 0x2c on a non-AArch64 object is an unknown opcode */
    spec.machine = MACH_X86_64;
    spec.ra_reg = 16;
    spec.fdes[0].instr = toggle_pc_instr;
    spec.fdes[0].instr_n = sizeof(toggle_pc_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = dwarf_expand_frame_instructions(o.cies[0],
        (Dwarf_Small *)toggle_pc_instr,
        sizeof(toggle_pc_instr), &head, &count, &err);
    TASK_CHECK(r == DW_DLV_ERROR);
    if (err) {
        dwarf_dealloc_error(o.dbg, err);
        err = 0;
    }
    close_object(&o);
    return 0;
}

/*  State: signing-pc arithmetic overflow takes the ordinary
    arithmetic-overflow error path. */
static int
run_state_overflow(void)
{
    /* set state 2 with sleb LLONG_MAX; * code_align(4) overflows */
    static const unsigned char fde_instr[] = {
        OP_SET_RA_STATE, 2,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x3f,
        OP_NOP
    };
    struct frame_spec spec;
    struct opened o;
    Dwarf_Ra_State ra;
    Dwarf_Addr row_pc = 0, next_pc = 0;
    Dwarf_Bool more = 0;
    Dwarf_Error err = 0;
    int r;

    memset(&spec, 0, sizeof(spec));
    spec.machine = MACH_AARCH64;
    spec.cie_aug = "";
    spec.code_align = 4;
    spec.data_align = -8;
    spec.ra_reg = 30;
    spec.cie_instr = (const unsigned char *)"";
    spec.cie_instr_n = 0;
    spec.nfde = 1;
    spec.fdes[0].loc = 0x1000;
    spec.fdes[0].range = 0x20;
    spec.fdes[0].instr = fde_instr;
    spec.fdes[0].instr_n = sizeof(fde_instr);
    TASK_CHECK(open_object(&spec, &o) == 0);
    r = dwarf_get_fde_ra_state(o.fdes[0], 0x1000, &ra,
        &row_pc, &more, &next_pc, &err);
    TASK_CHECK(r == DW_DLV_ERROR);
    if (err) {
        dwarf_dealloc_error(o.dbg, err);
    }
    close_object(&o);
    return 0;
}

const struct task_case task_cases[] = {
    { "Rows", "boundaries", run_rows_boundaries },
    { "Rows", "shared_cie", run_rows_shared_cie },
    { "State", "toggles_set", run_state_toggles_set },
    { "State", "remember_restore", run_state_remember_restore },
    { "State", "b_key", run_state_b_key },
    { "State", "eh_aug_align", run_state_eh_aug_align },
    { "State", "non_aarch64", run_state_non_aarch64 },
    { "State", "overflow", run_state_overflow },
    { "Decode", "three_opcodes", run_decode_three_opcodes },
    { "Decode", "errors", run_decode_errors }
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
