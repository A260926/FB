/* An unmodeled Parson entry point that returns a JSON_Value is outside the
 * modeled API subset: the checker must report unsupported and exit 2 rather
 * than treating the result as safe. */
#include "parson.h"

void unsupported_unmodeled(void) {
    JSON_Value *parsed = json_parse_string("{\"a\":1}");
    json_value_free(parsed);
}
