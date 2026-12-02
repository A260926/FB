/* High-bitdepth (10/12-bit) translation unit for the production adapter. */
#define SAMPLE uint16_t
#define TEMPLATE(name) name##_hbd
#define HBD

#include "clpf_prod_depth.c"
