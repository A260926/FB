/* Condition correlation: the same unmodified scalar condition appears at two
 * separate if statements. The removal in the first if's then-branch is only
 * reachable together with the second identical condition's then-branch, so
 * the stale alias use there is a real reachable misuse; the matching else
 * path (no removal) is safe. The compound (a && b) condition is correlated the
 * same way. */
#include "parson.h"

void correlated_repeat(int flag) {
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
    if (flag) {
        json_value_get_number(borrow);
    } else {
        json_value_get_number(borrow);
    }
    json_value_free(root);
}

void correlated_compound(int a, int b) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *child = json_value_init_array();
    JSON_Array *arr = json_value_get_array(child);
    JSON_Value *leaf = json_value_init_number(1);
    json_array_append_value(arr, leaf);
    json_object_set_value(obj, "child", child);
    JSON_Value *borrow = json_array_get_value(arr, 0);
    if (a && b) {
        json_object_remove(obj, "child");
    }
    if (a && b) {
        json_value_get_number(borrow);
    }
    json_value_free(root);
}
