#ifndef TASK_FIXTURE_H
#define TASK_FIXTURE_H
#include "lvgl.h"
#include <assert.h>
#include <stdio.h>
static void flush_ready(lv_display_t *d,const lv_area_t*a,uint8_t*p){(void)a;(void)p;lv_display_flush_ready(d);}
static void init_ui(void){
 lv_init();lv_display_t*d=lv_display_create(640,480);static uint32_t buf[640*20];
 lv_display_set_buffers(d,buf,NULL,sizeof(buf),LV_DISPLAY_RENDER_MODE_PARTIAL);lv_display_set_flush_cb(d,flush_ready);
 lv_obj_remove_style_all(lv_screen_active());
}
static lv_obj_t *plain(lv_obj_t*p,int w,int h){lv_obj_t*o=lv_obj_create(p);lv_obj_remove_style_all(o);lv_obj_set_size(o,w,h);return o;}
static lv_obj_t *text(lv_obj_t*p,int w,const char*s,const lv_font_t*f){lv_obj_t*o=lv_label_create(p);lv_obj_set_style_text_font(o,f,0);lv_obj_set_size(o,w,LV_SIZE_CONTENT);lv_label_set_text(o,s);return o;}
static void dump_box(const char*name,lv_obj_t*o){printf("%s x=%d y=%d width=%d height=%d\n",name,(int)lv_obj_get_x(o),(int)lv_obj_get_y(o),(int)lv_obj_get_width(o),(int)lv_obj_get_height(o));}
#endif
