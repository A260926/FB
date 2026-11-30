/* -*- indent-tabs-mode: nil -*-
 *
 * This file is part of Funchook.
 * https://github.com/kubo/funchook
 *
 * Funchook is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 2 of the License, or (at your
 * option) any later version.
 *
 * As a special exception, the copyright holders of this library give you
 * permission to link this library with independent modules to produce an
 * executable, regardless of the license terms of these independent
 * modules, and to copy and distribute the resulting executable under
 * terms of your choice, provided that you also meet, for each linked
 * independent module, the terms and conditions of the license of that
 * module. An independent module is a module which is not derived from or
 * based on this library. If you modify this library, you may extend this
 * exception to your version of the library, but you are not obliged to
 * do so. If you do not wish to do so, delete this exception statement
 * from your version.
 *
 * Funchook is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Funchook. If not, see <http://www.gnu.org/licenses/>.
 */
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <limits.h>
#include "funchook_internal.h"
#include "disasm.h"
#include "arm64_liveness.h"

#undef PAGE_SIZE
#define PAGE_SIZE 4096

// Rn at bit 9~5 (used by the absolute-jump writer below).
#define TO_RN(regno) ((regno) << 5)

static int to_regno(funchook_t *funchook, uint32_t avail_regs, uint32_t *regno)
{
    if (avail_regs & FUNCHOOK_ARM64_REG_X9) {
        *regno = 9;
    } else if (avail_regs & FUNCHOOK_ARM64_REG_X10) {
        *regno = 10;
    } else if (avail_regs & FUNCHOOK_ARM64_REG_X11) {
        *regno = 11;
    } else if (avail_regs & FUNCHOOK_ARM64_REG_X12) {
        *regno = 12;
    } else if (avail_regs & FUNCHOOK_ARM64_REG_X13) {
        *regno = 13;
    } else if (avail_regs & FUNCHOOK_ARM64_REG_X14) {
        *regno = 14;
    } else if (avail_regs & FUNCHOOK_ARM64_REG_X15) {
        *regno = 15;
    } else {
        funchook_set_error_message(funchook, "All caller-saved registers are used.");
        return FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS;
    }
    return 0;
}

static int funchook_write_relative_4g_jump(funchook_t *funchook, const uint32_t *src, const uint32_t *dst, uint32_t *out)
{
    intptr_t imm = ROUND_DOWN((size_t)dst, PAGE_SIZE) - ROUND_DOWN((size_t)src, PAGE_SIZE);
    uint32_t immlo = (uint32_t)(imm >> 12) & 0x03;
    uint32_t immhi = (uint32_t)(imm >> 14) & 0x7FFFFul;

    /* adrp x9, dst */
    out[0] = 0x90000009 | (immlo << 29) | (immhi << 5);
    /* br x9 */
    out[1] = 0xd61f0120;
    funchook_log(funchook, "  Write relative +/-4G jump 0x"ADDR_FMT" -> 0x"ADDR_FMT"\n",
                 (size_t)src, (size_t)dst);
    return 0;
}

static int funchook_write_absolute_jump(funchook_t *funchook, uint32_t *src, const uint32_t *dst, uint32_t avail_regs)
{
    uint32_t regno;
    int rv = to_regno(funchook, avail_regs, &regno);
    if (rv != 0) {
        return rv;
    }
    /* ldr x9, +8 */
    src[0] = 0x58000040 | regno;
    /* br x9 */
    src[1] = 0xd61f0120 | TO_RN(regno);
    /* addr */
    *(const uint32_t**)(src + 2) = dst;
    funchook_log(funchook, "  Write absolute jump 0x"ADDR_FMT" -> 0x"ADDR_FMT"\n",
                 (size_t)src, (size_t)dst);
    return 0;
}

static int funchook_write_jump_with_prehook(funchook_t *funchook, funchook_entry_t *entry, const uint8_t *dst)
{
    static const uint32_t template[TRANSIT_CODE_SIZE] = TRANSIT_CODE_TEMPLATE;
    memcpy(entry->transit, template, sizeof(template));
    extern void funchook_hook_caller_asm(void);
    *(void**)(entry->transit + TRANSIT_HOOK_CALLER_ADDR) = (void*)funchook_hook_caller_asm;
    funchook_log(funchook, "  Write jump 0x"ADDR_FMT" -> 0x"ADDR_FMT" with hook caller 0x"ADDR_FMT"\n",
                 (size_t)entry->transit, (size_t)dst, (size_t)funchook_hook_caller);
    return 0;
}

int funchook_make_trampoline(funchook_t *funchook, ip_displacement_t *disp, const insn_t *func, insn_t *trampoline, size_t *trampoline_size)
{
    /* Callers that know the real exit live set should use
     * funchook_make_trampoline_checked() instead. */
    return arm64_liveness_make_legacy(funchook, disp, func, trampoline, trampoline_size);
}

int funchook_fix_code(funchook_t *funchook, funchook_entry_t *entry, const ip_displacement_t *disp)
{
    void *hook_func = entry->hook_func ? entry->hook_func : entry->trampoline;

    /* func -> transit */
    funchook_write_relative_4g_jump(funchook, entry->target_func, entry->transit, entry->new_code);
    /* transit -> hook_func */
    if (entry->prehook) {
        funchook_write_jump_with_prehook(funchook, entry, hook_func);
    } else {
        funchook_write_absolute_jump(funchook, entry->transit, hook_func, FUNCHOOK_ARM64_REG_X9);
    }
    return 0;
}

void *funchook_arg_get_int_reg_addr(const funchook_arg_handle_t *arg_handle, int pos)
{
    return (void*)(arg_handle->base_pointer + 2  + pos);
}

void *funchook_arg_get_flt_reg_addr(const funchook_arg_handle_t *arg_handle, int pos)
{
    return (void*)(arg_handle->base_pointer + (2 + 10) + 2 * pos);
}

void *funchook_arg_get_stack_addr(const funchook_arg_handle_t *arg_handle, int pos)
{
    return (void*)(arg_handle->base_pointer + (2 + 10 + 16) + pos);
}
