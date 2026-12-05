/* Rebinding a pointer variable names a fresh identity: the new binding is
 * valid even though an earlier identity the variable used to point at was
 * released. A separate alias that still names the old subtree is reported
 * with its own (older) binding origin. */
#include "parson.h"

void alias_rebind(void) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *old_tree = json_value_init_array();
    JSON_Array *old_arr = json_value_get_array(old_tree);
    json_array_append_value(old_arr, json_value_init_number(1));
    json_object_set_value(obj, "old", old_tree);
    JSON_Value *alias = json_array_get_value(old_arr, 0);
    JSON_Value *stale = alias;
    json_object_remove(obj, "old");
    JSON_Value *fresh = json_value_init_number(2);
    json_object_set_value(obj, "fresh", fresh);
    alias = json_object_get_value(obj, "fresh");
    json_value_get_number(alias);
    json_value_get_number(stale);
    json_value_free(root);
}
