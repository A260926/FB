#include <stdint.h>
#include <stdio.h>
int32_t y262_timecode_is_valid(int32_t,int32_t,int32_t,int32_t,int32_t,int32_t);
int32_t y262_timecode_advance(int32_t,int32_t,int32_t,int32_t,int32_t,int32_t,int64_t,int32_t*,int32_t*,int32_t*,int32_t*);
int main(void){
  int h,m,s,f; int rc;
  /* 10 minute boundary: 00:09:59:29 + 1 => 00:10:00:00 */
  rc=y262_timecode_advance(30,1,0,9,59,29,1,&h,&m,&s,&f);
  printf("A rc=%d %02d:%02d:%02d;%02d\n",rc,h,m,s,f);
  /* non-tenth minute: 00:05:59:29 + 1 => 00:06:00;02 */
  rc=y262_timecode_advance(30,1,0,5,59,29,1,&h,&m,&s,&f);
  printf("B rc=%d %02d:%02d:%02d;%02d\n",rc,h,m,s,f);
  /* midnight wrap */
  rc=y262_timecode_advance(30,0,23,59,59,29,1,&h,&m,&s,&f);
  printf("C rc=%d %02d:%02d:%02d:%02d\n",rc,h,m,s,f);
  /* drop midnight: 23:59:59;29 + 1 => 00:00:00;00 (because next minute is tenth) */
  rc=y262_timecode_advance(30,1,23,59,59,29,1,&h,&m,&s,&f);
  printf("D rc=%d %02d:%02d:%02d;%02d\n",rc,h,m,s,f);
  /* invalid drop label at non tenth minute */
  printf("E valid=%d\n", y262_timecode_is_valid(30,1,0,5,0,0));
  printf("F valid=%d\n", y262_timecode_is_valid(30,1,0,10,0,0));
  /* 24-hour wrap drop */
  rc=y262_timecode_advance(30,1,0,0,0,0,30LL*60*60*24,&h,&m,&s,&f);
  printf("G rc=%d %02d:%02d:%02d;%02d\n",rc,h,m,s,f);
  return 0;
}
