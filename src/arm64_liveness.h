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
 * based on this library. If you modify this library, you may extend that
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
#ifndef ARM64_LIVENESS_H
#define ARM64_LIVENESS_H 1

#include <stddef.h>
#include <stdint.h>
#include "funchook_internal.h"

/*
 * Bounded, liveness-aware trampoline builder for AArch64.
 *
 * `code_size` is the number of bytes readable from `func`.  It must be a
 * non-zero multiple of 4 covering at least the two instruction words the
 * original entry relocates.  `exit_live` is a bitmap of x9..x15 values (only
 * bits FUNCHOOK_ARM64_LIVE_X9 .. FUNCHOOK_ARM64_LIVE_X15 are honoured) that
 * may still be read once control leaves the analysis region; it is the live-in
 * set of every exit edge (region end, branch out of region, RET).
 *
 * The generated sequence lives in the caller supplied `trampoline` buffer and
 * `*trampoline_size` receives the number of instruction words written.  On
 * failure `*trampoline_size` is set to zero and the caller's source bytes are
 * never touched.  This entry only produces encoded bytes; it never installs a
 * hook or writes to executable memory.
 */
#define FUNCHOOK_ARM64_LIVE_X9  (1u << 9)
#define FUNCHOOK_ARM64_LIVE_X15 (1u << 15)
#define FUNCHOOK_ARM64_LIVE_REGS (FUNCHOOK_ARM64_CORRUPTIBLE_REGS)

/* Build the bounded, liveness-aware trampoline.  The production entry point
 * funchook_make_trampoline_checked() is declared in funchook_internal.h and
 * implemented here. */
int funchook_make_trampoline_checked(funchook_t *funchook, ip_displacement_t *disp,
                                     const insn_t *func, size_t code_size,
                                     uint32_t exit_live, insn_t *trampoline,
                                     size_t *trampoline_size);

/*
 * Recover the reachable instructions of a bounded region and report the union
 * of the x9..x15 registers they read (and, when non-NULL, write).  The legacy
 * funchook_make_trampoline() entry uses the read union as a conservative
 * exit-live set to keep its historical acceptance behaviour.
 */
int arm64_liveness_reachable_regs(funchook_t *funchook, const insn_t *func,
                                  size_t code_size, uint32_t *reads,
                                  uint32_t *writes);

/*
 * Historical behaviour of funchook_make_trampoline(): relocate direct calls
 * (BL) as the old linear sweep did and treat every register read in the
 * reachable region as live at the exit.
 */
int arm64_liveness_make_legacy(funchook_t *funchook, ip_displacement_t *disp,
                               const insn_t *func, insn_t *trampoline,
                               size_t *trampoline_size);

#endif
