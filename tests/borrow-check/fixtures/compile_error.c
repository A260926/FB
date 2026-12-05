/* Invalid C: missing closing parenthesis. The checker must report a
 * compile-error fatal envelope and exit 2. */
#include "parson.h"

void compile_broken(void) {
    JSON_Value *root = json_value_init_object(;
    (void)root;
}
