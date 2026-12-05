/* Normal compilable/runable control for the borrow checker.
 * Links against the bundled parson.c; mirrors the ownership-safe patterns
 * from task_support/fixtures/normal.c without the assert/TASK_RUN scaffolding.
 * The borrow checker must report zero diagnostics on this file. */
#include "parson.h"
#include <stdio.h>

static int run_case(int flag) {
    JSON_Value *root = json_value_init_object();
    JSON_Object *obj = json_value_get_object(root);
    JSON_Value *group = json_value_init_array();
    JSON_Array *arr = json_value_get_array(group);
    JSON_Value *left = json_value_init_number(22);
    JSON_Value *right = json_value_init_number(33);
    if (json_array_append_value(arr, left) != JSONSuccess) return 1;
    if (json_array_append_value(arr, right) != JSONSuccess) return 2;
    if (json_object_set_value(obj, "group", group) != JSONSuccess) return 3;
    JSON_Value *sibling = json_value_init_number(11);
    if (json_object_set_value(obj, "sibling", sibling) != JSONSuccess) return 4;
    JSON_Value *borrow = json_array_get_value(arr, 1);
    JSON_Value *copy = json_value_deep_copy(group);
    JSON_Value *other = json_value_init_object();
    if (json_object_set_value(json_value_get_object(other), "no", group) == JSONSuccess) return 5;
    if (flag) {
        if (json_array_remove(arr, 0) != JSONSuccess) return 6;
        if (json_value_get_number(json_array_get_value(arr, 0)) != 33.0) return 7;
        if (json_value_get_number(borrow) != 33.0) return 8;
    } else {
        if (json_value_get_number(json_array_get_value(arr, 0)) != 22.0) return 9;
    }
    if (json_object_remove(obj, "group") != JSONSuccess) return 10;
    if (json_value_get_number(sibling) != 11.0) return 11;
    if (json_value_get_number(json_array_get_value(json_value_get_array(copy), 0)) != 22.0) return 12;
    borrow = json_object_get_value(obj, "sibling");
    if (json_value_get_number(borrow) != 11.0) return 13;
    json_value_free(copy);
    json_value_free(other);
    json_value_free(root);
    return 0;
}

int main(void) {
    if (run_case(0) != 0) {
        puts("BORROW_CONTROL_FAIL flag=0");
        return 1;
    }
    if (run_case(1) != 0) {
        puts("BORROW_CONTROL_FAIL flag=1");
        return 2;
    }
    puts("BORROW_CONTROL_OK");
    return 0;
}
