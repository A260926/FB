#include "parson.h"
#include <assert.h>
#ifdef TASK_RUN
#include <stdio.h>
#endif
static void healthy(int flag) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *group = json_value_init_array();
    JSON_Array *arr = json_value_get_array(group);
    JSON_Value *left = json_value_init_number(22);
    JSON_Value *right = json_value_init_number(33);
    assert(json_array_append_value(arr, left) == JSONSuccess);
    assert(json_array_append_value(arr, right) == JSONSuccess);
    assert(json_object_set_value(obj, "group", group) == JSONSuccess);
    JSON_Value *sibling = json_value_init_number(11);
    assert(json_object_set_value(obj, "sibling", sibling) == JSONSuccess);
    JSON_Value *borrow = json_array_get_value(arr, 1);
    JSON_Value *copy = json_value_deep_copy(group);
    JSON_Value *other = json_value_init_object();
    assert(json_object_set_value(json_value_get_object(other), "no", group) == JSONFailure);
    if (flag) { assert(json_array_remove(arr, 0) == JSONSuccess); }
    if (flag) {
        assert(json_value_get_number(json_array_get_value(arr, 0)) == 33);
        assert(json_value_get_number(borrow) == 33);
    } else {
        assert(json_value_get_number(json_array_get_value(arr, 0)) == 22);
    }
    assert(json_object_remove(obj, "group") == JSONSuccess);
    assert(json_value_get_number(sibling) == 11);
    assert(json_value_get_number(json_array_get_value(json_value_get_array(copy), 0)) == 22);
    borrow = json_object_get_value(obj, "sibling");
    assert(json_value_get_number(borrow) == 11);
    json_value_free(copy);
    json_value_free(other);
    json_value_free(root);
}
#ifdef TASK_RUN
int main(void) { healthy(0); healthy(1); puts("NORMAL_VALUES sibling=11 shifted=33 copy=22 flags=2"); return 0; }
#endif
