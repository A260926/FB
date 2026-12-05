#include "parson.h"
void stale(void) {
    JSON_Value *root = json_value_init_object();
    JSON_Value *child = json_value_init_array();
    JSON_Array *arr = json_value_get_array(child);
    json_array_append_value(arr, json_value_init_number(7));
    json_object_set_value(json_value_get_object(root), "x", child);
    JSON_Value *borrow = json_array_get_value(arr, 0);
    json_object_remove(json_value_get_object(root), "x");
    json_value_get_number(borrow);
    json_value_free(root);
}
