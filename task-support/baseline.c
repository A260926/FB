#include "fixture.h"
int main(void){
 init_ui();
 lv_obj_t*p=plain(lv_screen_active(),300,LV_SIZE_CONTENT);
 lv_obj_t*l=text(p,160,"alpha beta gamma delta epsilon zeta eta theta iota kappa lambda",&lv_font_montserrat_14);
 lv_obj_update_layout(p);int wide=lv_obj_get_height(l);assert(wide>16);
 lv_obj_set_width(l,80);lv_obj_update_layout(p);int narrow=lv_obj_get_height(l);assert(narrow>wide);assert(lv_obj_get_height(p)==narrow);
 printf("NORMAL wrapped label width160 height=%d width80 height=%d parent=%d\n",wide,narrow,(int)lv_obj_get_height(p));lv_obj_delete(p);
 p=plain(lv_screen_active(),220,LV_SIZE_CONTENT);lv_obj_set_flex_flow(p,LV_FLEX_FLOW_ROW);lv_obj_set_style_pad_column(p,10,0);lv_obj_set_flex_align(p,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_START);
 lv_obj_t*a=plain(p,40,20),*b=plain(p,60,30);lv_obj_update_layout(p);
 assert(lv_obj_get_x(a)==0&&lv_obj_get_x(b)==50&&lv_obj_get_y(a)==0&&lv_obj_get_y(b)==0&&lv_obj_get_height(p)==30);
 printf("NORMAL flex start x0=0 x1=50 track_height=30\n");lv_obj_delete(p);
 p=plain(lv_screen_active(),220,LV_SIZE_CONTENT);lv_obj_set_flex_flow(p,LV_FLEX_FLOW_ROW);lv_obj_set_style_pad_column(p,10,0);
 a=text(p,LV_SIZE_CONTENT,"alpha beta gamma delta epsilon zeta eta theta iota kappa lambda",&lv_font_montserrat_14);lv_obj_set_flex_grow(a,1);b=plain(p,40,20);
 lv_obj_update_layout(p);assert(lv_obj_get_width(a)==170);int h1=lv_obj_get_height(a);
 lv_obj_set_width(p,160);lv_obj_update_layout(p);assert(lv_obj_get_width(a)==110);int h2=lv_obj_get_height(a);assert(h2>=h1);dump_box("NORMAL grow resized label",a);
 lv_deinit();puts("BASELINE PASS 3 production scenarios");return 0;
}
