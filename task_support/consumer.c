#include "libudis86/entry_select.h"
#include <stdio.h>
int main(void) {
 const uint8_t code[]={0xc3};
 const struct ud_entry_candidate roots[]={{0,7,1}};
 struct ud_entry_selection *r=0;
 int rc=ud_select_entries64(code,sizeof code,roots,1,&r);
 if(rc!=UD_ENTRY_OK || !r) return 11;
 if(r->selected_mask!=1 || r->total_weight!=7 || r->instruction_count!=1) {
  ud_entry_selection_free(r);return 12;
 }
 ud_entry_selection_free(r);puts("ENTRY_API_OK mask=1 weight=7 instructions=1");return 0;
}
