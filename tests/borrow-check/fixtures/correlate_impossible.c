/* Impossible-branch splicing: the removal happens only when flag is true;
 * the stale alias is used only in the `if (!flag)` branch, which is the
 * path where the removal did not happen. A path-sensitive checker that merged
 * branch states would warn here; condition correlation must not. */
#include "parson.h"

void impossible_splice(int flag) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *child = json_value_init_array();
    JSON_Array *arr = json_value_get_array(child);
    JSON_Value *leaf = json_value_init_number(5);
    json_array_append_value(arr, leaf);
    json_object_set_value(obj, "child", child);
    JSON_Value *borrow = json_array_get_value(arr, 0);
    if (flag) {
        json_object_remove(obj, "child");
    }
    if (!flag) {
        json_value_get_number(borrow);
    }
    json_value_free(root);
}
