#include "lvgl.h"
#include "src/misc/lv_text_private.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);exit(1);}}while(0)
static unsigned changes, inserts, flushes;
static void changed(lv_event_t *e){if(lv_event_get_code(e)==LV_EVENT_VALUE_CHANGED)changes++;if(lv_event_get_code(e)==LV_EVENT_INSERT)inserts++;}
static void flush(lv_display_t *d,const lv_area_t*a,uint8_t*p){(void)a;(void)p;flushes++;lv_display_flush_ready(d);}
int main(void){
 lv_init();
 lv_display_t*d=lv_display_create(320,240);CHECK(d);
 static uint8_t buffer[320*20*4];
 lv_display_set_color_format(d,LV_COLOR_FORMAT_ARGB8888);
 lv_display_set_buffers(d,buffer,NULL,sizeof(buffer),LV_DISPLAY_RENDER_MODE_PARTIAL);
 lv_display_set_flush_cb(d,flush);
 lv_obj_t*ta=lv_textarea_create(lv_screen_active());CHECK(ta);
 lv_obj_set_size(ta,120,70);
 lv_textarea_set_text(ta,"ab\xc3\xa9");
 lv_textarea_set_cursor_pos(ta,1);
 lv_obj_add_event_cb(ta,changed,LV_EVENT_ALL,NULL);
 lv_textarea_add_text(ta,"XY");
 CHECK(strcmp(lv_textarea_get_text(ta),"aXYb\xc3\xa9")==0);
 CHECK(lv_text_get_encoded_length(lv_textarea_get_text(ta))==5);
 CHECK(strlen(lv_textarea_get_text(ta))==6);
 CHECK(lv_textarea_get_cursor_pos(ta)==3);
 CHECK(changes==1&&inserts==1);
 lv_textarea_set_max_length(ta,5);lv_textarea_add_text(ta,"Z");
 CHECK(changes==1&&lv_text_get_encoded_length(lv_textarea_get_text(ta))==5);
 lv_obj_update_layout(ta);
 lv_point_t p0,p3;lv_obj_t*label=lv_textarea_get_label(ta);
 lv_label_get_letter_pos(label,0,&p0);lv_label_get_letter_pos(label,3,&p3);
 CHECK(p3.x>p0.x&&p3.y==p0.y);
 lv_refr_now(d);CHECK(flushes>0);
 printf("normal utf8_bytes=6 codepoints=5 cursor=3 insert=1 change=1\n");
 printf("layout caret_dx=%d caret_dy=%d flushes=%u\n",(int)(p3.x-p0.x),(int)(p3.y-p0.y),flushes);
 printf("BASELINE_PASS\n");
 lv_obj_delete(ta);lv_display_delete(d);lv_deinit();return 0;
}
