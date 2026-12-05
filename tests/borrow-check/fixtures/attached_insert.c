/* A value that already has a parent is rejected by json_object_set_value and
 * json_array_append_value: both containers keep their state. Here `group` is
 * attached to `root`; the attempt to insert it into `other` must not reparent
 * it. Freeing root therefore releases the leaf alias, while `other` stays
 * empty. A checker that wrongly applied the failed insertion would miss the
 * final use-after-release. */
#include "parson.h"

void attached_insert_failure(void) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *group = json_value_init_array();
    JSON_Array *arr = json_value_get_array(group);
    JSON_Value *leaf = json_value_init_number(5);
    json_array_append_value(arr, leaf);
    json_object_set_value(obj, "group", group);
    JSON_Value *other = json_value_init_object();
    JSON_Object *other_obj = json_value_get_object(other);
    json_object_set_value(other_obj, "group", group);
    JSON_Value *leaf_alias = json_array_get_value(arr, 0);
    json_value_free(root);
    json_value_get_number(leaf_alias);
    json_value_free(other);
}
