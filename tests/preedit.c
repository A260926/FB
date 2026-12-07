/**
 * Tests for the textarea composition (IME preedit) API.
 * Driven by task_support/driver.c through task_support/check.h.
 */
#include "lvgl.h"
#include "src/misc/lv_text_private.h"
#include "../task_support/check.h"
#include <string.h>

#define E_ACUTE "\xc3\xa9"                 /* é */
#define CJK_ZHONG "\xe4\xb8\xad"           /* 中 */
#define FORMAL_ABCD "AB" E_ACUTE "CD"      /* ABéCD: 5 codepoints, é at index 2 */

static lv_display_t * disp;
static unsigned flush_count;
static unsigned changed_events;
static unsigned insert_events;

static void flush_cb(lv_display_t * d, const lv_area_t * a, uint8_t * p)
{
    (void)a;
    (void)p;
    flush_count++;
    lv_display_flush_ready(d);
}

static void test_setup(void)
{
    lv_init();
    disp = lv_display_create(320, 240);
    static uint8_t buf[320 * 20 * 4];
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_ARGB8888);
    lv_display_set_buffers(disp, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);
    flush_count = 0;
    changed_events = 0;
    insert_events = 0;
}

static void test_teardown(void)
{
    lv_display_delete(disp);
    disp = NULL;
    lv_deinit();
}

static void reset_counters(void)
{
    changed_events = 0;
    insert_events = 0;
}

static void count_cb(lv_event_t * e)
{
    switch(lv_event_get_code(e)) {
        case LV_EVENT_VALUE_CHANGED: changed_events++; break;
        case LV_EVENT_INSERT: insert_events++; break;
        default: break;
    }
}

/*Create a textarea with deterministic, theme-independent geometry*/
static lv_obj_t * make_textarea(int32_t x, int32_t y, int32_t w, int32_t h)
{
    lv_obj_t * ta = lv_textarea_create(lv_screen_active());
    lv_obj_set_pos(ta, x, y);
    lv_obj_set_size(ta, w, h);
    lv_obj_set_style_pad_all(ta, 0, 0);
    lv_obj_set_style_border_width(ta, 0, 0);
    lv_obj_set_style_text_letter_space(ta, 0, 0);
    lv_obj_set_style_text_line_space(ta, 0, 0);
    lv_obj_set_style_pad_all(ta, 0, LV_PART_CURSOR);
    lv_obj_set_style_border_width(ta, 0, LV_PART_CURSOR);
    return ta;
}

/*Create a plain label mirroring the textarea label's text layout*/
static lv_obj_t * make_reference_label(int32_t x, int32_t y, int32_t w)
{
    lv_obj_t * ref = lv_label_create(lv_screen_active());
    lv_obj_set_pos(ref, x, y);
    lv_obj_set_width(ref, w);
    lv_obj_set_style_pad_all(ref, 0, 0);
    lv_obj_set_style_text_letter_space(ref, 0, 0);
    lv_obj_set_style_text_line_space(ref, 0, 0);
    return ref;
}

/*The composition cursor area, relative to the textarea's label*/
static void composition_cursor_rel(lv_obj_t * ta, lv_area_t * rel)
{
    lv_area_t area;
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_area_t label_coords;
    lv_textarea_composition_get_cursor_area(ta, &area);
    lv_obj_get_coords(label, &label_coords);
    rel->x1 = area.x1 - label_coords.x1;
    rel->y1 = area.y1 - label_coords.y1;
    rel->x2 = area.x2 - label_coords.x1;
    rel->y2 = area.y2 - label_coords.y1;
}

/*==================== projection ====================*/

/*The spec's multibyte example: formal ABéCD, begin(2,3), candidates xy then 中é*/
static int case_projection_multibyte(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_textarea_set_cursor_pos(ta, 4);
    lv_textarea_set_text_selection(ta, true);
    lv_label_set_text_selection_start(label, 1);
    lv_label_set_text_selection_end(label, 3);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);
    reset_counters();

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    /*The committed value, the label's own text and the formal cursor are
     *untouched; the composed-over é leaves the display immediately*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(strcmp(lv_label_get_text(label), FORMAL_ABCD) == 0);
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABCD") == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 4);
    TASK_CHECK(changed_events == 0 && insert_events == 0);

    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABxyCD") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(strcmp(lv_label_get_text(label), FORMAL_ABCD) == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 4);
    TASK_CHECK(changed_events == 0 && insert_events == 0);

    TASK_CHECK(lv_textarea_composition_update(ta, CJK_ZHONG E_ACUTE, 1, 2));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "AB" CJK_ZHONG E_ACUTE "CD") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(changed_events == 0 && insert_events == 0);

    /*Cancel: the original é and the original selection are all back*/
    TASK_CHECK(lv_textarea_composition_cancel(ta));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), FORMAL_ABCD) == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 4);
    TASK_CHECK(lv_label_get_text_selection_start(label) == 1);
    TASK_CHECK(lv_label_get_text_selection_end(label) == 3);
    TASK_CHECK(changed_events == 0 && insert_events == 0);

    test_teardown();
    return 0;
}

/*Consecutive updates replace the candidate as a whole; empty candidate allowed*/
static int case_projection_consecutive_updates(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);
    reset_counters();

    TASK_CHECK(lv_textarea_composition_begin(ta, 1, 2));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "A" E_ACUTE "CD") == 0);

    TASK_CHECK(lv_textarea_composition_update(ta, "x", 0, 1));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "Ax" E_ACUTE "CD") == 0);
    TASK_CHECK(lv_textarea_composition_update(ta, "xyz", 1, 3));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "Axyz" E_ACUTE "CD") == 0);
    /*Empty candidate: only prefix + suffix remains on display*/
    TASK_CHECK(lv_textarea_composition_update(ta, "", 0, 0));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "A" E_ACUTE "CD") == 0);
    TASK_CHECK(lv_textarea_composition_update(ta, "q", 0, 1));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "Aq" E_ACUTE "CD") == 0);

    /*The formal value never followed the candidates*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(changed_events == 0 && insert_events == 0);

    TASK_CHECK(lv_textarea_composition_cancel(ta));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), FORMAL_ABCD) == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    test_teardown();
    return 0;
}

/*The label's display projection is separate from the text it holds*/
static int case_projection_label_projection(void)
{
    test_setup();
    lv_obj_t * label = lv_label_create(lv_screen_active());
    lv_obj_set_pos(label, 5, 5);
    lv_obj_set_width(label, 40);
    lv_obj_set_style_pad_all(label, 0, 0);
    lv_label_set_text(label, "zz");

    /*Without a projection the displayed text is the label's own text*/
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "zz") == 0);

    lv_label_set_display_text(label, "abcdefgh");
    TASK_CHECK(strcmp(lv_label_get_text(label), "zz") == 0);
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "abcdefgh") == 0);

    /*Letter positions are measured from the projection: the reference label
     *with the same real text must produce the same geometry*/
    lv_obj_t * ref = make_reference_label(100, 5, 40);
    lv_label_set_text(ref, "abcdefgh");
    lv_obj_update_layout(lv_screen_active());

    lv_point_t p_proj, p_ref;
    lv_label_get_letter_pos(label, 6, &p_proj);
    lv_label_get_letter_pos(ref, 6, &p_ref);
    TASK_CHECK(p_proj.x == p_ref.x && p_proj.y == p_ref.y);
    TASK_CHECK(p_proj.y > 0); /*the projection wraps inside the 40px width*/

    /*Removing the projection falls back to the label's own text*/
    lv_label_set_display_text(label, NULL);
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "zz") == 0);
    lv_label_get_letter_pos(label, 1, &p_proj);
    TASK_CHECK(p_proj.y == 0);

    test_teardown();
    return 0;
}

/*The composition selection lives in projection coordinates on the label*/
static int case_projection_selection_mapping(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_textarea_set_text_selection(ta, true);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    /*No candidate yet: no composition selection is shown*/
    TASK_CHECK(lv_label_get_text_selection_start(label) == LV_LABEL_TEXT_SELECTION_OFF);
    TASK_CHECK(lv_label_get_text_selection_end(label) == LV_LABEL_TEXT_SELECTION_OFF);

    /*Candidate selection [1,2) maps to display index start+1 .. start+2*/
    TASK_CHECK(lv_textarea_composition_update(ta, "wxyz", 1, 2));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABwxyzCD") == 0);
    TASK_CHECK(lv_label_get_text_selection_start(label) == 3);
    TASK_CHECK(lv_label_get_text_selection_end(label) == 4);

    TASK_CHECK(lv_textarea_composition_update(ta, "wxyz", 0, 4));
    TASK_CHECK(lv_label_get_text_selection_start(label) == 2);
    TASK_CHECK(lv_label_get_text_selection_end(label) == 6);

    /*Empty selection clears the highlight again*/
    TASK_CHECK(lv_textarea_composition_update(ta, "wxyz", 2, 2));
    TASK_CHECK(lv_label_get_text_selection_start(label) == LV_LABEL_TEXT_SELECTION_OFF);
    TASK_CHECK(lv_label_get_text_selection_end(label) == LV_LABEL_TEXT_SELECTION_OFF);

    TASK_CHECK(lv_textarea_composition_cancel(ta));
    test_teardown();
    return 0;
}

/*==================== geometry ====================*/

/*The composition cursor rectangle matches a normal label's real font metrics*/
static int case_geometry_cursor_area_matches_label(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_t * ref = make_reference_label(200, 10, 120);
    lv_label_set_text(ref, "ABxyCD");

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    lv_obj_update_layout(lv_screen_active());

    /*Composition cursor at display index 2+2 = 4 (before 'C')*/
    lv_point_t p;
    lv_label_get_letter_pos(ref, 4, &p);
    lv_area_t rel;
    composition_cursor_rel(ta, &rel);
    TASK_CHECK(rel.x1 == p.x);
    TASK_CHECK(rel.y1 == p.y);

    /*Cursor height comes from the real font, width from the letter under it*/
    const lv_font_t * font = lv_obj_get_style_text_font(ta, LV_PART_MAIN);
    int32_t font_h = lv_font_get_line_height(font);
    int32_t letter_w = lv_font_get_glyph_width(font, 'C', '\0');
    TASK_CHECK(rel.y2 - rel.y1 + 1 == font_h);
    TASK_CHECK(rel.x2 - rel.x1 + 1 == letter_w);

    /*Moving the composition cursor inside the candidate moves the rectangle*/
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 1));
    lv_obj_update_layout(lv_screen_active());
    lv_label_get_letter_pos(ref, 3, &p);
    composition_cursor_rel(ta, &rel);
    TASK_CHECK(rel.x1 == p.x);
    TASK_CHECK(rel.y1 == p.y);

    TASK_CHECK(lv_textarea_composition_cancel(ta));
    test_teardown();
    return 0;
}

/*The candidate re-wraps when the width or line spacing changes; the committed
 *value stays unchanged. Geometry is always compared to a normal label.*/
static int case_geometry_wrap_resize_reflow(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 60, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_t * ref = make_reference_label(200, 10, 60);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xyxyxyxy", 0, 8));
    /*Display: AB + xyxyxyxy + CD, cursor at index 10*/
    lv_label_set_text(ref, "ABxyxyxyxyCD");
    lv_obj_update_layout(lv_screen_active());

    lv_point_t p;
    lv_area_t rel;
    lv_label_get_letter_pos(ref, 10, &p);
    TASK_CHECK(p.y > 0); /*wrapped to a later line in the narrow width*/
    composition_cursor_rel(ta, &rel);
    TASK_CHECK(rel.x1 == p.x && rel.y1 == p.y);

    /*Widen: the candidate re-flows, still tracking the reference label*/
    lv_obj_set_width(ta, 120);
    lv_obj_set_width(ref, 120);
    lv_obj_update_layout(lv_screen_active());
    lv_label_get_letter_pos(ref, 10, &p);
    composition_cursor_rel(ta, &rel);
    TASK_CHECK(rel.x1 == p.x && rel.y1 == p.y);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    /*Line spacing change: the candidate re-lays out again*/
    lv_obj_set_style_text_line_space(ta, 8, 0);
    lv_obj_set_style_text_line_space(ref, 8, 0);
    lv_obj_set_width(ta, 60);
    lv_obj_set_width(ref, 60);
    lv_obj_update_layout(lv_screen_active());
    lv_label_get_letter_pos(ref, 10, &p);
    composition_cursor_rel(ta, &rel);
    TASK_CHECK(rel.x1 == p.x && rel.y1 == p.y);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    /*The projection really goes through the software draw chain*/
    lv_refr_now(disp);
    TASK_CHECK(flush_count > 0);

    TASK_CHECK(lv_textarea_composition_cancel(ta));
    test_teardown();
    return 0;
}

/*Update scrolls to show the composition cursor; ancestor scrolls are reflected*/
static int case_geometry_scroll_and_ancestor(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 40);
    lv_textarea_set_text(ta, "");

    TASK_CHECK(lv_textarea_composition_begin(ta, 0, 0));
    TASK_CHECK(lv_textarea_composition_update(ta, "one\ntwo\nthree\nfour\nfive\nsix", 0, 27));
    lv_tick_inc(2000);
    lv_timer_handler();

    /*Like normal input, the update scrolled the last line into view*/
    TASK_CHECK(lv_obj_get_scroll_top(ta) > 0);
    lv_area_t area;
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta, &area));
    lv_area_t content;
    lv_obj_get_content_coords(ta, &content);
    TASK_CHECK(area.y1 >= content.y1 && area.y2 <= content.y2);

    /*Ancestor scrolling shifts the reported rectangle by the same amount*/
    lv_obj_t * cont = lv_obj_create(lv_screen_active());
    lv_obj_set_pos(cont, 0, 0);
    lv_obj_set_size(cont, 200, 100);
    lv_obj_t * ta2 = make_textarea(10, 10, 100, 120);
    lv_obj_set_parent(ta2, cont);
    lv_textarea_set_text(ta2, FORMAL_ABCD);
    TASK_CHECK(lv_textarea_composition_begin(ta2, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta2, "xy", 0, 2));
    lv_obj_update_layout(lv_screen_active());

    lv_area_t before, after;
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta2, &before));
    lv_obj_scroll_to_y(cont, 30, LV_ANIM_OFF);
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta2, &after));
    TASK_CHECK(after.y1 == before.y1 - 30);
    TASK_CHECK(after.y2 == before.y2 - 30);
    TASK_CHECK(after.x1 == before.x1 && after.x2 == before.x2);

    test_teardown();
    return 0;
}

/*Without an active composition the getter reports false and does not touch the area*/
static int case_geometry_no_composition_no_touch(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);

    lv_area_t area;
    area.x1 = 11;
    area.y1 = 22;
    area.x2 = 33;
    area.y2 = 44;
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(area.x1 == 11 && area.y1 == 22 && area.x2 == 33 && area.y2 == 44);

    /*Also false again once the session ended*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(lv_textarea_composition_cancel(ta));
    area.x1 = 55;
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(area.x1 == 55);

    test_teardown();
    return 0;
}

/*==================== commit ====================*/

static int case_commit_basic_events_cursor(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_textarea_set_text_selection(ta, true);
    lv_label_set_text_selection_start(label, 0);
    lv_label_set_text_selection_end(label, 2);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, CJK_ZHONG E_ACUTE, 0, 2));
    reset_counters();
    TASK_CHECK(lv_textarea_composition_commit(ta));

    /*The last candidate replaces the formal range*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "AB" CJK_ZHONG E_ACUTE "CD") == 0);
    /*Cursor lands at the end of the inserted text: 2 + 2 codepoints*/
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 4);
    /*Text selection is cleared*/
    TASK_CHECK(!lv_textarea_text_is_selected(ta));
    TASK_CHECK(lv_label_get_text_selection_start(label) == LV_LABEL_TEXT_SELECTION_OFF);
    /*Exactly one INSERT and one VALUE_CHANGED, not per character*/
    TASK_CHECK(insert_events == 1);
    TASK_CHECK(changed_events == 1);
    /*The session is over and the display is the committed text*/
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "AB" CJK_ZHONG E_ACUTE "CD") == 0);
    lv_area_t area;
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));

    test_teardown();
    return 0;
}

static int case_commit_insert_and_delete(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    /*Empty range: pure insertion before 'C'*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 3, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    reset_counters();
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "AB" E_ACUTE "xyCD") == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 5);
    TASK_CHECK(insert_events == 1 && changed_events == 1);

    /*Empty candidate: deletes the range*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 3, 5));
    TASK_CHECK(lv_textarea_composition_update(ta, "", 0, 0));
    reset_counters();
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "AB" E_ACUTE "CD") == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 3);
    TASK_CHECK(insert_events == 1 && changed_events == 1);

    /*Committing right after begin (candidate never updated) deletes the range*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    reset_counters();
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABCD") == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 2);
    TASK_CHECK(insert_events == 1 && changed_events == 1);

    test_teardown();
    return 0;
}

static void rewrite_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    /*Rewrite only the composition candidates; passing everything else through
     *keeps normal edits (and the char-by-char max_length path) unaffected*/
    const char * txt = lv_event_get_param(e);
    if(txt && (strcmp(txt, "xy") == 0 || strcmp(txt, "x") == 0)) {
        lv_textarea_set_insert_replace((lv_obj_t *)lv_event_get_current_target(e), "ZZ");
    }
}

static void reject_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    lv_textarea_set_insert_replace((lv_obj_t *)lv_event_get_current_target(e), "");
}

/*An INSERT handler may rewrite the committed candidate; the rewrite is checked
 *as a whole against the limits*/
static int case_commit_insert_rewrite(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, rewrite_cb, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    reset_counters();
    TASK_CHECK(lv_textarea_composition_commit(ta));
    /*The rewritten text was inserted instead of the candidate*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABZZCD") == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 4);
    TASK_CHECK(insert_events == 1 && changed_events == 1);

    /*The rewrite is checked as a whole: candidate "x" fits max_length 5
     *(5-1+1) but the rewritten "ZZ" does not (5-1+2)*/
    lv_textarea_set_max_length(ta, 5);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "x", 0, 1));
    reset_counters();
    TASK_CHECK(!lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(changed_events == 0);
    /*The session and its candidate survived the failed commit*/
    TASK_CHECK(strcmp(lv_label_get_display_text(lv_textarea_get_label(ta)), "ABxCD") == 0);
    TASK_CHECK(lv_textarea_composition_cancel(ta));

    test_teardown();
    return 0;
}

/*An INSERT handler may reject the commit entirely: nothing changes*/
static int case_commit_insert_reject(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, reject_cb, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    reset_counters();
    TASK_CHECK(!lv_textarea_composition_commit(ta));
    /*Rejected: the committed text, the candidate and the session survive*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABxyCD") == 0);
    TASK_CHECK(changed_events == 0);
    TASK_CHECK(insert_events == 1); /*the INSERT itself was still sent*/

    /*Without the rejecting handler the same session commits normally*/
    lv_obj_remove_event_cb(ta, reject_cb);
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABxyCD") == 0);
    TASK_CHECK(changed_events == 1);

    test_teardown();
    return 0;
}

static lv_obj_t * other_ta;

static void other_insert_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    const char * txt = lv_event_get_param(e);
    if(txt && strcmp(txt, "Q") == 0) lv_textarea_set_insert_replace(other_ta, "ZZ");
}

static void main_insert_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    /*Editing another text area from the INSERT handler must not leak its
     *replacement text into this object's commit*/
    lv_textarea_add_text(other_ta, "Q");
}

static int case_commit_insert_edits_other(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    other_ta = make_textarea(10, 90, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, main_insert_cb, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(other_ta, other_insert_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    TASK_CHECK(lv_textarea_composition_commit(ta));

    /*This object committed its own candidate; the other object applied its
     *own replacement "ZZ" for its own insert*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABxyCD") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(other_ta), "ZZ") == 0);

    other_ta = NULL;
    test_teardown();
    return 0;
}

static void self_edit_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    lv_textarea_set_text((lv_obj_t *)lv_event_get_current_target(e), "reset");
}

/*If the INSERT handler edits this very object, its edit is kept and the
 *composition ends without overwriting it*/
static int case_commit_insert_edits_self(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, self_edit_cb, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    reset_counters();
    TASK_CHECK(!lv_textarea_composition_commit(ta));

    /*The handler's own value survived; the candidate did not overwrite it*/
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "reset") == 0);
    /*The composition was terminated by the handler's edit*/
    lv_area_t area;
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    /*Only the handler's own VALUE_CHANGED was sent, the commit added none*/
    TASK_CHECK(changed_events == 1);
    TASK_CHECK(insert_events == 1);

    test_teardown();
    return 0;
}

/*==================== limits ====================*/

/*The spec's max_length example: replacing é with 中é makes 6 codepoints*/
static int case_limits_max_length(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_textarea_set_max_length(ta, 5);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, CJK_ZHONG E_ACUTE, 0, 2));
    reset_counters();

    /*5 - 1 + 2 = 6 > 5: rejected as a whole, nothing truncated*/
    TASK_CHECK(!lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(changed_events == 0);
    /*The candidate and the composition selection are still there*/
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "AB" CJK_ZHONG E_ACUTE "CD") == 0);
    TASK_CHECK(lv_label_get_text_selection_start(label) == 2);
    TASK_CHECK(lv_label_get_text_selection_end(label) == 4);

    /*Raising the limit lets the very same session commit*/
    lv_textarea_set_max_length(ta, 6);
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "AB" CJK_ZHONG E_ACUTE "CD") == 0);
    TASK_CHECK(changed_events == 1);

    test_teardown();
    return 0;
}

/*The whole candidate is checked against accepted_chars*/
static int case_limits_accepted_chars(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_textarea_set_accepted_chars(ta, "ABCD" E_ACUTE);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, CJK_ZHONG E_ACUTE, 0, 2));
    reset_counters();
    /*中 is not in the accepted list: the whole candidate is rejected*/
    TASK_CHECK(!lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);
    TASK_CHECK(changed_events == 0);
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "AB" CJK_ZHONG E_ACUTE "CD") == 0);

    /*No partial acceptance: "xC" is rejected even though 'C' is allowed*/
    TASK_CHECK(lv_textarea_composition_update(ta, "xC", 0, 2));
    TASK_CHECK(!lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    /*A fully accepted candidate commits*/
    TASK_CHECK(lv_textarea_composition_update(ta, E_ACUTE "A", 0, 2));
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "AB" E_ACUTE "ACD") == 0);
    TASK_CHECK(changed_events == 1);

    /*An empty candidate is trivially accepted (deletes the range)*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 0, 1));
    TASK_CHECK(lv_textarea_composition_update(ta, "", 0, 0));
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "B" E_ACUTE "ACD") == 0);

    test_teardown();
    return 0;
}

/*Invalid object types, modes, UTF-8 and ranges are rejected with the state kept*/
static int case_limits_invalid_args(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);

    /*Out-of-text and inverted ranges*/
    TASK_CHECK(!lv_textarea_composition_begin(ta, 4, 3));
    TASK_CHECK(!lv_textarea_composition_begin(ta, 0, 6));
    TASK_CHECK(!lv_textarea_composition_begin(ta, 7, 7));
    TASK_CHECK(!lv_textarea_composition_cancel(ta));

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    /*No nested begin on the same object*/
    TASK_CHECK(!lv_textarea_composition_begin(ta, 0, 1));

    /*Invalid UTF-8 candidates: lone lead byte, bad byte, surrogate, overlong*/
    TASK_CHECK(!lv_textarea_composition_update(ta, "\xc3", 0, 1));
    TASK_CHECK(!lv_textarea_composition_update(ta, "a\xff", 0, 2));
    TASK_CHECK(!lv_textarea_composition_update(ta, "\xed\xa0\x80", 0, 1));
    TASK_CHECK(!lv_textarea_composition_update(ta, "\xc0\x80", 0, 1));
    /*Invalid selection ranges and NULL text*/
    TASK_CHECK(!lv_textarea_composition_update(ta, "xy", 2, 1));
    TASK_CHECK(!lv_textarea_composition_update(ta, "xy", 0, 3));
    TASK_CHECK(!lv_textarea_composition_update(ta, NULL, 0, 0));
    /*The previous (empty) candidate survived all of it*/
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABCD") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    /*The session is still usable after the rejected calls*/
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABxyCD") == 0);
    TASK_CHECK(lv_textarea_composition_cancel(ta));

    /*No session: update/commit/cancel all fail*/
    TASK_CHECK(!lv_textarea_composition_update(ta, "xy", 0, 2));
    TASK_CHECK(!lv_textarea_composition_commit(ta));
    TASK_CHECK(!lv_textarea_composition_cancel(ta));

    /*Wrong object type*/
    lv_obj_t * btn = lv_button_create(lv_screen_active());
    lv_area_t area;
    TASK_CHECK(!lv_textarea_composition_begin(btn, 0, 0));
    TASK_CHECK(!lv_textarea_composition_update(btn, "x", 0, 1));
    TASK_CHECK(!lv_textarea_composition_commit(btn));
    TASK_CHECK(!lv_textarea_composition_cancel(btn));
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(btn, &area));

    /*Password and one-line modes reject begin*/
    lv_textarea_set_password_mode(ta, true);
    TASK_CHECK(!lv_textarea_composition_begin(ta, 0, 1));
    lv_textarea_set_password_mode(ta, false);
    lv_textarea_set_one_line(ta, true);
    TASK_CHECK(!lv_textarea_composition_begin(ta, 0, 1));
    lv_textarea_set_one_line(ta, false);
    TASK_CHECK(lv_textarea_composition_begin(ta, 0, 1));
    TASK_CHECK(lv_textarea_composition_cancel(ta));

    /*Invalid UTF-8 in the committed text itself rejects begin*/
    lv_textarea_set_text(ta, "a\xff" "b");
    TASK_CHECK(!lv_textarea_composition_begin(ta, 0, 1));
    lv_textarea_set_text(ta, FORMAL_ABCD);
    TASK_CHECK(lv_textarea_composition_begin(ta, 0, 1));
    TASK_CHECK(lv_textarea_composition_cancel(ta));

    test_teardown();
    return 0;
}

/*==================== lifecycle ====================*/

/*Two text areas compose independently at the same time*/
static int case_lifecycle_two_textareas(void)
{
    test_setup();
    lv_obj_t * ta1 = make_textarea(10, 10, 120, 60);
    lv_obj_t * ta2 = make_textarea(10, 90, 120, 60);
    lv_obj_t * label1 = lv_textarea_get_label(ta1);
    lv_obj_t * label2 = lv_textarea_get_label(ta2);
    lv_textarea_set_text(ta1, "one");
    lv_textarea_set_text(ta2, "two");
    lv_obj_add_event_cb(ta1, count_cb, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(ta2, count_cb, LV_EVENT_ALL, NULL);
    reset_counters();

    TASK_CHECK(lv_textarea_composition_begin(ta1, 1, 2));
    TASK_CHECK(lv_textarea_composition_update(ta1, "X", 0, 1));
    TASK_CHECK(lv_textarea_composition_begin(ta2, 0, 1));
    TASK_CHECK(lv_textarea_composition_update(ta2, "YY", 0, 2));

    TASK_CHECK(strcmp(lv_label_get_display_text(label1), "oXe") == 0);
    TASK_CHECK(strcmp(lv_label_get_display_text(label2), "YYwo") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta1), "one") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta2), "two") == 0);

    /*Committing one does not disturb the other's session*/
    TASK_CHECK(lv_textarea_composition_commit(ta1));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta1), "oXe") == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta1) == 2);
    TASK_CHECK(strcmp(lv_label_get_display_text(label2), "YYwo") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta2), "two") == 0);
    TASK_CHECK(insert_events == 1 && changed_events == 1);

    TASK_CHECK(lv_textarea_composition_cancel(ta2));
    TASK_CHECK(strcmp(lv_label_get_display_text(label2), "two") == 0);
    TASK_CHECK(insert_events == 1 && changed_events == 1);

    test_teardown();
    return 0;
}

/*Deleting a composing text area releases its session; others keep working*/
static int case_lifecycle_delete_mid_composition(void)
{
    test_setup();
    lv_obj_t * survivor = make_textarea(10, 90, 120, 60);
    lv_textarea_set_text(survivor, "keep");
    lv_obj_add_event_cb(survivor, count_cb, LV_EVENT_ALL, NULL);

    int i;
    for(i = 0; i < 20; i++) {
        lv_obj_t * ta = make_textarea(10, 10, 120, 60);
        lv_textarea_set_text(ta, FORMAL_ABCD);
        TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
        TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
        lv_obj_delete(ta); /*must release the candidate and the projection*/
    }

    /*Deleting a parent deletes a composing child too*/
    lv_obj_t * cont = lv_obj_create(lv_screen_active());
    lv_obj_t * child_ta = lv_textarea_create(cont);
    lv_textarea_set_text(child_ta, FORMAL_ABCD);
    TASK_CHECK(lv_textarea_composition_begin(child_ta, 1, 2));
    TASK_CHECK(lv_textarea_composition_update(child_ta, "zz", 0, 2));
    lv_obj_delete(cont);

    /*The surviving text area still composes and commits normally*/
    reset_counters();
    TASK_CHECK(lv_textarea_composition_begin(survivor, 1, 2));
    TASK_CHECK(lv_textarea_composition_update(survivor, "A", 0, 1));
    TASK_CHECK(lv_textarea_composition_commit(survivor));
    TASK_CHECK(strcmp(lv_textarea_get_text(survivor), "kAep") == 0);
    TASK_CHECK(changed_events == 1 && insert_events == 1);

    test_teardown();
    return 0;
}

/*Formal edits cancel the session first, then apply to the committed text*/
static int case_lifecycle_formal_edits_cancel(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);
    lv_area_t area;

    /*set_text cancels*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    lv_textarea_set_text(ta, "new");
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "new") == 0);

    /*add_text cancels and edits the committed text*/
    lv_textarea_set_text(ta, FORMAL_ABCD);
    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    lv_textarea_add_text(ta, "1");
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD "1") == 0);

    /*delete_char cancels and edits the committed text*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 1, 2));
    TASK_CHECK(lv_textarea_composition_update(ta, "zz", 0, 2));
    lv_textarea_delete_char(ta);
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    /*Moving the formal cursor cancels*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "q", 0, 1));
    lv_textarea_set_cursor_pos(ta, 0);
    TASK_CHECK(!lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    /*Normal input continues afterwards*/
    reset_counters();
    lv_textarea_add_text(ta, "Z");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "Z" FORMAL_ABCD) == 0);
    TASK_CHECK(changed_events == 1 && insert_events == 1);

    test_teardown();
    return 0;
}

/*Resizing and scrolling do not cancel the session*/
static int case_lifecycle_resize_scroll_keep(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 40);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_area_t area;

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xyxyxyxy", 0, 8));

    lv_obj_set_width(ta, 60);
    lv_obj_update_layout(lv_screen_active());
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABxyxyxyxyCD") == 0);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    lv_obj_set_style_text_line_space(ta, 6, 0);
    lv_obj_update_layout(lv_screen_active());
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), FORMAL_ABCD) == 0);

    lv_obj_scroll_to_y(ta, 5, LV_ANIM_OFF);
    TASK_CHECK(lv_textarea_composition_get_cursor_area(ta, &area));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), "ABxyxyxyxyCD") == 0);

    TASK_CHECK(lv_textarea_composition_cancel(ta));
    TASK_CHECK(strcmp(lv_label_get_display_text(label), FORMAL_ABCD) == 0);

    test_teardown();
    return 0;
}

/*Normal input continues after commit and after cancel*/
static int case_lifecycle_continue_after_commit_cancel(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_textarea_set_text(ta, FORMAL_ABCD);
    lv_textarea_set_cursor_pos(ta, 1);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);

    TASK_CHECK(lv_textarea_composition_begin(ta, 2, 3));
    TASK_CHECK(lv_textarea_composition_update(ta, "xy", 0, 2));
    TASK_CHECK(lv_textarea_composition_commit(ta));
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABxyCD") == 0);

    reset_counters();
    lv_textarea_add_text(ta, "Q");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABxyQCD") == 0);
    TASK_CHECK(changed_events == 1 && insert_events == 1);

    /*After a cancel the remembered cursor is back and editing continues*/
    TASK_CHECK(lv_textarea_composition_begin(ta, 0, 1));
    TASK_CHECK(lv_textarea_composition_update(ta, "z", 0, 1));
    TASK_CHECK(lv_textarea_composition_cancel(ta));
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 5);
    reset_counters();
    lv_textarea_add_char(ta, 'W');
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ABxyQWCD") == 0);
    TASK_CHECK(changed_events == 1 && insert_events == 1);

    test_teardown();
    return 0;
}

/*==================== legacy ====================*/

/*Normal input, limits, cursor moves and events behave as before*/
static int case_legacy_normal_input(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, "ab" E_ACUTE);
    lv_textarea_set_cursor_pos(ta, 1);
    lv_obj_add_event_cb(ta, count_cb, LV_EVENT_ALL, NULL);
    reset_counters();

    lv_textarea_add_text(ta, "XY");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "aXYb" E_ACUTE) == 0);
    TASK_CHECK(lv_text_get_encoded_length(lv_textarea_get_text(ta)) == 5);
    TASK_CHECK(strlen(lv_textarea_get_text(ta)) == 6);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 3);
    TASK_CHECK(changed_events == 1 && insert_events == 1);

    lv_textarea_set_max_length(ta, 5);
    lv_textarea_add_text(ta, "Z");
    TASK_CHECK(changed_events == 1);
    TASK_CHECK(lv_text_get_encoded_length(lv_textarea_get_text(ta)) == 5);

    lv_obj_update_layout(ta);
    lv_point_t p0, p3;
    lv_label_get_letter_pos(label, 0, &p0);
    lv_label_get_letter_pos(label, 3, &p3);
    TASK_CHECK(p3.x > p0.x && p3.y == p0.y);

    lv_textarea_delete_char(ta);
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "aXb" E_ACUTE) == 0);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 2);
    lv_textarea_cursor_left(ta);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 1);
    lv_textarea_cursor_right(ta);
    TASK_CHECK(lv_textarea_get_cursor_pos(ta) == 2);

    test_teardown();
    return 0;
}

/*Password mode still hides the text while reporting the real value*/
static int case_legacy_password(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_password_bullet(ta, "*");
    lv_textarea_set_password_show_time(ta, 0);
    lv_textarea_set_password_mode(ta, true);

    lv_textarea_set_text(ta, "sec");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "sec") == 0);
    TASK_CHECK(strcmp(lv_label_get_text(label), "***") == 0);

    lv_textarea_add_char(ta, 'x');
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "secx") == 0);
    TASK_CHECK(strcmp(lv_label_get_text(label), "****") == 0);

    lv_textarea_set_password_mode(ta, false);
    TASK_CHECK(strcmp(lv_label_get_text(label), "secx") == 0);

    test_teardown();
    return 0;
}

/*One-line mode still ignores line breaks*/
static int case_legacy_one_line(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 30);
    lv_textarea_set_one_line(ta, true);
    TASK_CHECK(lv_textarea_get_one_line(ta));

    lv_textarea_add_text(ta, "ab");
    lv_textarea_add_char(ta, '\n');
    lv_textarea_add_char(ta, '\r');
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ab") == 0);

    lv_textarea_set_one_line(ta, false);
    lv_textarea_add_char(ta, '\n');
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "ab\n") == 0);

    test_teardown();
    return 0;
}

/*Text selection behavior is preserved*/
static int case_legacy_selection(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);
    lv_obj_t * label = lv_textarea_get_label(ta);
    lv_textarea_set_text(ta, "select me");
    lv_textarea_set_text_selection(ta, true);
    TASK_CHECK(lv_textarea_get_text_selection(ta));

    lv_label_set_text_selection_start(label, 0);
    lv_label_set_text_selection_end(label, 6);
    TASK_CHECK(lv_textarea_text_is_selected(ta));
    TASK_CHECK(lv_label_get_text_selection_start(label) == 0);
    TASK_CHECK(lv_label_get_text_selection_end(label) == 6);

    lv_textarea_clear_selection(ta);
    TASK_CHECK(!lv_textarea_text_is_selected(ta));
    TASK_CHECK(lv_label_get_text_selection_start(label) == LV_LABEL_TEXT_SELECTION_OFF);

    test_teardown();
    return 0;
}

static void legacy_replace_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    const char * txt = lv_event_get_param(e);
    if(txt && strcmp(txt, "a") == 0) {
        lv_textarea_set_insert_replace((lv_obj_t *)lv_event_get_current_target(e), "b");
    }
}

static void legacy_reject_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_INSERT) return;
    lv_textarea_set_insert_replace((lv_obj_t *)lv_event_get_current_target(e), "");
}

/*The INSERT replace/reject mechanism for normal input is preserved*/
static int case_legacy_insert_replace(void)
{
    test_setup();
    lv_obj_t * ta = make_textarea(10, 10, 120, 70);

    lv_obj_add_event_cb(ta, legacy_replace_cb, LV_EVENT_ALL, NULL);
    lv_textarea_add_text(ta, "a");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "b") == 0);
    lv_obj_remove_event_cb(ta, legacy_replace_cb);

    lv_obj_add_event_cb(ta, legacy_reject_cb, LV_EVENT_ALL, NULL);
    lv_textarea_add_text(ta, "x");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "b") == 0);
    lv_obj_remove_event_cb(ta, legacy_reject_cb);

    lv_textarea_add_text(ta, "c");
    TASK_CHECK(strcmp(lv_textarea_get_text(ta), "bc") == 0);

    test_teardown();
    return 0;
}

/*==================== registration ====================*/

const struct task_case task_cases[] = {
    {"projection", "multibyte",              case_projection_multibyte},
    {"projection", "consecutive_updates",    case_projection_consecutive_updates},
    {"projection", "label_projection",       case_projection_label_projection},
    {"projection", "selection_mapping",      case_projection_selection_mapping},
    {"geometry",   "cursor_area_matches",    case_geometry_cursor_area_matches_label},
    {"geometry",   "wrap_resize_reflow",     case_geometry_wrap_resize_reflow},
    {"geometry",   "scroll_and_ancestor",    case_geometry_scroll_and_ancestor},
    {"geometry",   "no_composition_no_touch", case_geometry_no_composition_no_touch},
    {"commit",     "basic_events_cursor",    case_commit_basic_events_cursor},
    {"commit",     "insert_and_delete",      case_commit_insert_and_delete},
    {"commit",     "insert_rewrite",         case_commit_insert_rewrite},
    {"commit",     "insert_reject",          case_commit_insert_reject},
    {"commit",     "insert_edits_other",     case_commit_insert_edits_other},
    {"commit",     "insert_edits_self",      case_commit_insert_edits_self},
    {"limits",     "max_length",             case_limits_max_length},
    {"limits",     "accepted_chars",         case_limits_accepted_chars},
    {"limits",     "invalid_args",           case_limits_invalid_args},
    {"lifecycle",  "two_textareas",          case_lifecycle_two_textareas},
    {"lifecycle",  "delete_mid_composition", case_lifecycle_delete_mid_composition},
    {"lifecycle",  "formal_edits_cancel",    case_lifecycle_formal_edits_cancel},
    {"lifecycle",  "resize_scroll_keep",     case_lifecycle_resize_scroll_keep},
    {"lifecycle",  "continue_after",         case_lifecycle_continue_after_commit_cancel},
    {"legacy",     "normal_input",           case_legacy_normal_input},
    {"legacy",     "password",               case_legacy_password},
    {"legacy",     "one_line",               case_legacy_one_line},
    {"legacy",     "selection",              case_legacy_selection},
    {"legacy",     "insert_replace",         case_legacy_insert_replace},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
