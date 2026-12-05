/* Array removal shifts later elements down but never frees the shifted
 * nodes: aliases to shifted identities stay valid until that identity is
 * itself removed at its new index. */
#include "parson.h"

void array_shift(void) {
    JSON_Value *group = json_value_init_array();
    JSON_Array *arr = json_value_get_array(group);
    JSON_Value *first = json_value_init_number(1);
    JSON_Value *second = json_value_init_number(2);
    JSON_Value *third = json_value_init_number(3);
    json_array_append_value(arr, first);
    json_array_append_value(arr, second);
    json_array_append_value(arr, third);
    JSON_Value *middle = json_array_get_value(arr, 1);
    JSON_Value *third_alias = json_array_get_value(arr, 2);
    json_array_remove(arr, 0);
    json_value_get_number(middle);
    json_value_get_number(third_alias);
    json_array_remove(arr, 1);
    json_value_get_number(third_alias);
    json_value_get_number(middle);
    json_value_free(group);
}
