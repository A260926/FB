/* User loop touching JSON_Array with a dynamic index: explicitly unsupported,
 * the checker must exit 2 with a location and reason instead of assuming
 * safety. */
#include "parson.h"

void unsupported_loop(JSON_Value *root) {
    JSON_Array *arr = json_value_get_array(root);
    for (int i = 0; i < 3; i++) {
        json_array_get_value(arr, i);
    }
}
