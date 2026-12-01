/* examples/entry_select.c
 *
 * Worked example for the udis86 entry-point selection API.
 *
 * The six bytes
 *
 *     B8 90 C3 90 C3 C3
 *
 * decode three candidate starts (offsets 0, 1 and 3):
 *
 *   offset 0: B8 90 C3 90 C3   mov eax, 0xC390C390   (length 5)
 *             C3                ret
 *             Its 5-byte instruction interval covers offsets 1..4, so it
 *             overlaps the closures starting at 1 and 3.
 *   offset 1: 90                nop
 *             C3                ret                       (offsets 1, 2)
 *   offset 3: 90                nop
 *             C3                ret                       (offsets 3, 4)
 *
 * Offsets 1 and 3 are mutually compatible (their half-open intervals are
 * adjacent but disjoint) and together carry weight 6 + 6 = 12, which
 * beats the single offset-0 root of weight 9.  The expected answer is
 * therefore the candidate set at offsets 1 and 3.
 *
 * Build (from the repository root, after task_support/build.sh):
 *   cc -std=c99 -O2 -I. examples/entry_select.c .task-build/libudis86.a \
 *      -o .task-build/example
 */
#include "libudis86/entry_select.h"

#include <stdio.h>

int main(void)
{
    static const uint8_t code[] = {
        0xB8, 0x90, 0xC3, 0x90, 0xC3, 0xC3
    };
    /* Original input indices: 0 -> offset 0 (weight 9),
     *                         1 -> offset 1 (weight 6),
     *                         2 -> offset 3 (weight 6). */
    const struct ud_entry_candidate roots[] = {
        { 0, 9, 0 },
        { 1, 6, 0 },
        { 3, 6, 0 }
    };
    static const size_t expected_offsets[] = { 1, 2, 3, 4 };

    struct ud_entry_selection *result = NULL;
    int rc;
    size_t i;
    int ok = 1;

    rc = ud_select_entries64(code, sizeof(code), roots,
                             sizeof(roots) / sizeof(roots[0]), &result);
    if (rc != UD_ENTRY_OK || result == NULL) {
        fprintf(stderr, "entry_select: unexpected status %d\n", rc);
        return 1;
    }

    /* Mask bits refer to roots[] indices: offsets 1 and 3 are indices
     * 1 and 2 -> mask = (1<<1)|(1<<2) = 6. */
    if (result->selected_mask != 0x6u) {
        fprintf(stderr, "entry_select: selected_mask=0x%x expected 0x6\n",
                result->selected_mask);
        ok = 0;
    }
    if (result->total_weight != 12) {
        fprintf(stderr, "entry_select: total_weight=%llu expected 12\n",
                (unsigned long long) result->total_weight);
        ok = 0;
    }
    if (result->instruction_count != sizeof(expected_offsets) /
                                        sizeof(expected_offsets[0])) {
        fprintf(stderr, "entry_select: instruction_count=%zu expected 4\n",
                result->instruction_count);
        ok = 0;
    }
    if (result->instruction_count ==
            sizeof(expected_offsets) / sizeof(expected_offsets[0])) {
        for (i = 0; i < result->instruction_count; ++i) {
            if (result->instructions[i].offset != expected_offsets[i]) {
                fprintf(stderr,
                        "entry_select: instruction[%zu].offset=%zu "
                        "expected %zu\n", i,
                        result->instructions[i].offset,
                        expected_offsets[i]);
                ok = 0;
            }
        }
    }

    /* The reports preserve original indices and mark the two chosen
     * candidates as selected. */
    for (i = 0; i < result->root_count; ++i) {
        const struct ud_entry_root_report *rp = &result->roots[i];
        int want_selected = (rp->offset == 1 || rp->offset == 3);
        if (rp->selected != want_selected ||
            rp->state != (want_selected ? UD_ROOT_SELECTED
                                         : UD_ROOT_EXCLUDED_CONFLICT)) {
            fprintf(stderr,
                    "entry_select: root offset %zu state=%d selected=%d\n",
                    rp->offset, rp->state, rp->selected);
            ok = 0;
        }
    }

    ud_entry_selection_free(result);
    ud_entry_selection_free(NULL);

    if (!ok) {
        return 1;
    }
    puts("ENTRY_EXAMPLE_OK");
    return 0;
}
