/*
  Copyright (C) 2026 David Anderson. All Rights Reserved.

  This program is free software; you can redistribute it
  and/or modify it under the terms of version 2.1 of the
  GNU Lesser General Public License as published by the Free
  Software Foundation.

  This program is distributed in the hope that it would be
  useful, but WITHOUT ANY WARRANTY; without even the implied
  warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
  PURPOSE.

  Further, this software is distributed without any warranty
  that it is free of the rightful claim of any third person
  regarding infringement or the like.  Any license provided
  herein, whether implied or otherwise, applies only to this
  software file.  Patent licenses, if any, provided herein
  do not apply to combinations of this program with other
  software, or any other product whatsoever.

  You should have received a copy of the GNU Lesser General
  Public License along with this program; if not, write the
  Free Software Foundation, Inc., 51 Franklin Street - Fifth
  Floor, Boston MA 02110-1301, USA.

*/

/*  AADWARF64 2026Q3 AArch64 return-address signing state.

    This file only records the descriptive signing metadata
    produced by CFI opcodes 0x2b, 0x2c and 0x2d.  It neither
    authenticates addresses nor performs stack unwinding; the
    actual instruction interpretation happens in the shared
    frame interpreter in dwarf_frame_cfa_read.c.  */

#include <config.h>

#include <stdlib.h> /* calloc() free() */
#include <string.h> /* memset() */

#if defined(_WIN32) && defined(HAVE_STDAFX_H)
#include "stdafx.h"
#endif /* HAVE_STDAFX_H */

#ifdef HAVE_STDINT_H
#include <stdint.h> /* uintptr_t */
#endif /* HAVE_STDINT_H */

#include "dwarf.h"
#include "libdwarf.h"
#include "dwarf_local_malloc.h"
#include "libdwarf_private.h"
#include "dwarf_base_types.h"
#include "dwarf_opaque.h"
#include "dwarf_elf_defines.h"
#include "dwarf_alloc.h"
#include "dwarf_error.h"
#include "dwarf_util.h"
#include "dwarf_frame.h"

/*  Only ELF AArch64 objects assign the signing meaning to
    0x2b/0x2c/0x2d.  Other objects keep the historical
    DW_CFA_GNU_window_save behavior of 0x2d and reject the
    other two opcodes as before. */
int
_dwarf_frame_object_is_aarch64(Dwarf_Debug dbg)
{
    if (!dbg) {
        return 0;
    }
    return (dbg->de_obj_machine == EM_AARCH64);
}

/*  Return the return-address signing state for the row
    applicable to pc_requested.  The row is produced by the
    ordinary frame interpreter (and its per-FDE cache), so the
    state here cannot diverge from the CFA/register rows.  */
int
dwarf_get_fde_ra_state(Dwarf_Fde fde,
    Dwarf_Addr      pc_requested,
    Dwarf_Ra_State *ra_state_out,
    Dwarf_Addr     *row_pc_out,
    Dwarf_Bool     *has_more_rows_out,
    Dwarf_Addr     *subsequent_pc_out,
    Dwarf_Error    *error)
{
    Dwarf_Debug dbg = 0;
    struct Dwarf_Frame_s *fde_frame_table = 0;
    Dwarf_Unsigned table_real_data_size = 0;
    Dwarf_Cie cie = 0;
    int res = DW_DLV_ERROR;

    if (!ra_state_out) {
        _dwarf_error(NULL, error, DW_DLE_DEBUGFRAME_ERROR);
        return DW_DLV_ERROR;
    }
    FDE_NULL_CHECKS_AND_SET_DBG(fde, dbg);
    /*  The signing instructions have their AADWARF64 meaning
        only on AArch64.  Leave every other object alone. */
    if (!_dwarf_frame_object_is_aarch64(dbg)) {
        return DW_DLV_NO_ENTRY;
    }
    res = _dwarf_validate_register_numbers(dbg,error);
    if (res == DW_DLV_ERROR) {
        return res;
    }
    cie = fde->fd_cie;
    if (!cie) {
        _dwarf_error(dbg, error, DW_DLE_NO_CIE_FOR_FDE);
        return DW_DLV_ERROR;
    }
    fde_frame_table = &(fde->fd_fde_frame_table);
    table_real_data_size = dbg->de_frame_reg_rules_entry_count;
    /*  Reuse the exact memoization used by the single-register
        query so interleaved CFA/register/row/RA calls share one
        interpreter and one cached row.  An all-registers call may
        have borrowed a caller-owned regtable; in that case (or a
        changed pc) rebuild our own owned table. */
    if (!fde->fd_have_fde_frame_tab  ||
        fde->fd_fde_pc_requested != pc_requested ||
        !fde_frame_table->fr_owns_regtable) {
        if (fde->fd_have_fde_frame_tab) {
            _dwarf_empty_frame_table(fde_frame_table);
            fde->fd_have_fde_frame_tab = FALSE;
        }
        res = _dwarf_initialize_frame_table(dbg, fde_frame_table,
            table_real_data_size, NULL, error);
        if (res != DW_DLV_OK) {
            return res;
        }
    }
    res = _dwarf_get_fde_info_for_a_pc_row(fde,
        pc_requested, fde_frame_table,
        dbg->de_frame_cfa_col_number,
        has_more_rows_out, subsequent_pc_out,
        NULL /* no iterator data */,
        error);
    if (res != DW_DLV_OK) {
        _dwarf_empty_frame_table(fde_frame_table);
        fde->fd_have_fde_frame_tab = FALSE;
        return res;
    }
    ra_state_out->ra_state = fde_frame_table->fr_ra_state;
    ra_state_out->ra_signing_pc =
        fde_frame_table->fr_ra_signing_pc;
    ra_state_out->ra_b_key = cie->ci_ra_b_key;
    if (row_pc_out) {
        *row_pc_out = fde_frame_table->fr_loc;
    }
    fde->fd_have_fde_frame_tab = TRUE;
    fde->fd_fde_pc_requested = pc_requested;
    return DW_DLV_OK;
}
