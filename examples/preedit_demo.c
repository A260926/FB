/**
 * @file preedit_demo.c
 *
 * Demonstrates the textarea composition (IME preedit) API on a real text area.
 * The candidate text is shown inside the widget and wraps with it, while the
 * committed (business) value stays stable until the composition is committed.
 *
 * Build it against the same static library as the tests, e.g.:
 *   cc -std=c99 -O0 -g -DLV_CONF_SKIP -DLV_LABEL_TEXT_SELECTION=1 \
 *      -DLV_USE_STDLIB_MALLOC=LV_STDLIB_CLIB -DLV_USE_STDLIB_STRING=LV_STDLIB_CLIB \
 *      -DLV_USE_STDLIB_SPRINTF=LV_STDLIB_CLIB -DLV_USE_LOG=0 \
 *      -I. -Iinclude -Iinclude/lvgl -Iinclude/lvgl_private \
 *      examples/preedit_demo.c .task-build/liblvgl.a -lm -o .task-build/preedit_demo
 */
#include "lvgl.h"
#include <stdio.h>

static void flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    (void)area;
    (void)px_map;
    lv_display_flush_ready(disp);
}

static void show_state(const char * what, lv_obj_t * ta)
{
    lv_obj_t * label = lv_textarea_get_label(ta);
    printf("%-28s display=\"%s\" formal=\"%s\"\n", what,
           lv_label_get_display_text(label), lv_textarea_get_text(ta));
}

int main(void)
{
    lv_init();

    lv_display_t * disp = lv_display_create(320, 240);
    static uint8_t buf[320 * 20 * 4];
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_ARGB8888);
    lv_display_set_buffers(disp, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    lv_obj_t * ta = lv_textarea_create(lv_screen_active());
    lv_obj_set_size(ta, 160, 80);
    lv_obj_center(ta);
    lv_textarea_set_text(ta, "AB\xc3\xa9" "CD"); /*ABéCD: é is codepoint index 2*/
    show_state("formal before composition:", ta);

    /*The IME starts a composition replacing codepoints [2,3) — the é*/
    if(!lv_textarea_composition_begin(ta, 2, 3)) {
        printf("composition begin failed\n");
        return 1;
    }

    /*The user types: the candidate shows in place and participates in
     *wrapping, but the committed value does not follow it*/
    lv_textarea_composition_update(ta, "xy", 0, 2);
    show_state("candidate \"xy\":", ta);

    lv_textarea_composition_update(ta, "\xe4\xb8\xad\xc3\xa9", 1, 2); /*中é*/
    show_state("candidate \"中é\":", ta);

    /*Where the IME should place its candidate window (screen coordinates)*/
    lv_area_t cursor_area;
    if(lv_textarea_composition_get_cursor_area(ta, &cursor_area)) {
        printf("composition cursor on screen: (%ld,%ld)-(%ld,%ld)\n",
               (long)cursor_area.x1, (long)cursor_area.y1,
               (long)cursor_area.x2, (long)cursor_area.y2);
    }

    /*Commit: the last candidate replaces the range, the cursor lands after it
     *and exactly one INSERT + one VALUE_CHANGED is emitted*/
    lv_textarea_composition_commit(ta);
    show_state("formal after commit:", ta);

    /*A cancelled composition leaves the committed value untouched*/
    lv_textarea_composition_begin(ta, 0, 1);
    lv_textarea_composition_update(ta, "temp", 0, 4);
    show_state("candidate \"temp\":", ta);

    /*Render a frame: the draw chain uses the same projection as the layout*/
    lv_refr_now(disp);
    printf("rendered with the projection active: OK\n");

    lv_textarea_composition_cancel(ta);
    show_state("formal after cancel:", ta);

    lv_obj_delete(ta);
    lv_display_delete(disp);
    lv_deinit();
    return 0;
}
