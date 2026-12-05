/* Indirect call through a function pointer whose signature involves
 * JSON_Value: not modeled, exit 2 with a location and reason. */
#include "parson.h"

void unsupported_indirect(void) {
    JSON_Value *(*make)(void) = json_value_init_object;
    JSON_Value *value = make();
    json_value_free(value);
}
