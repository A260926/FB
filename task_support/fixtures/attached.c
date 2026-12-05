#include "parson.h"
void attached(void) {
    JSON_Value *root = json_value_init_array();
    JSON_Value *child = json_value_init_number(7);
    json_array_append_value(json_value_get_array(root), child);
    json_value_free(child);
}
