#include "api.h"

/* Two calls in one function on the same source line:
 *  - the first is safe,
 *  - the second accesses exactly one element past the end.
 * The buffer size and the index value are only paired per call, so the safe
 * call must not be combined with the index of the unsafe call.
 */
void entry(void)
{
    int small[4] = {0};
    int large[20] = {0};
    relay(2, small); relay(19, large);
}
