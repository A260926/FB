/* Parson calls nested inside ordinary assert() expressions must still be
 * analyzed: the removal call inside the first assert releases the subtree,
 * and the read inside the second assert is a reachable use-after-release.
 * The assert runtime mechanism itself is otherwise ignored. */
#include "parson.h"
#include <assert.h>

void assert_expression_calls(void) {
    JSON_Value *root = json_value_init_object();
    JSON_Value *child = json_value_init_array();
    JSON_Array *arr = json_value_get_array(child);
    json_array_append_value(arr, json_value_init_number(7));
    json_object_set_value(json_value_get_object(root), "x", child);
    JSON_Value *borrow = json_array_get_value(arr, 0);
    assert(json_object_remove(json_value_get_object(root), "x") == JSONSuccess);
    assert(json_value_get_number(borrow) == 7);
    json_value_free(root);
}
