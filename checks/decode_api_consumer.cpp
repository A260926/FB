#include "src/riscv-disas.h"
#include "checks/decode_api_checks.h"
int main(void) {
    decode_api_checks();
    puts("DECODE_API_CPP_OK widths=2,4 truncated=1,3 unchanged=1");
    return 0;
}
