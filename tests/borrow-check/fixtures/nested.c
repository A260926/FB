/* Nested object/array descendants: removing an outer member releases the
 * whole subtree, so a deep alias is use-after-release; an unrelated sibling
 * member stays alive even though Parson compacts the object slot array. */
#include "parson.h"

void nested_descendants(int flag) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *root_obj = json_value_get_object(root);
    JSON_Value *outer = json_value_init_object();
    JSON_Object *outer_obj = json_value_get_object(outer);
    JSON_Value *inner = json_value_init_array();
    JSON_Array *inner_arr = json_value_get_array(inner);
    JSON_Value *leaf = json_value_init_number(42);
    json_array_append_value(inner_arr, leaf);
    json_object_set_value(outer_obj, "inner", inner);
    json_object_set_value(root_obj, "outer", outer);
    JSON_Value *leaf_alias = json_array_get_value(inner_arr, 0);
    JSON_Value *sibling = json_value_init_number(7);
    json_object_set_value(root_obj, "sibling", sibling);
    json_object_remove(root_obj, "outer");
    json_value_get_number(leaf_alias);
    json_value_get_number(sibling);
    json_value_free(root);
}
