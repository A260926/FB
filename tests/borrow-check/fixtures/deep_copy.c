/* json_value_deep_copy creates an independent identity tree. Removing the
 * original member does not invalidate the copy alias; freeing the copy later
 * invalidates the copy's own alias. The original leaf alias is invalidated by
 * the object removal instead. */
#include "parson.h"

void deep_copy_independent(void) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *group = json_value_init_array();
    JSON_Array *arr = json_value_get_array(group);
    JSON_Value *leaf = json_value_init_number(11);
    json_array_append_value(arr, leaf);
    json_object_set_value(obj, "group", group);
    JSON_Value *copy = json_value_deep_copy(group);
    JSON_Value *copy_leaf = json_array_get_value(json_value_get_array(copy), 0);
    json_object_remove(obj, "group");
    json_value_get_number(copy_leaf);
    json_value_get_number(leaf);
    json_value_free(copy);
    json_value_get_number(copy_leaf);
    json_value_free(root);
}
