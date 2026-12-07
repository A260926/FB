#include <samplerate.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define N 1024
#define CH 2
#define CAP 4096
static float input[N*CH], reference[CAP*CH], actual[CAP*CH];
struct feed { long position, calls, eof_calls; };
static long source(void *ctx, float **data) {
  struct feed *f = ctx;
  f->calls++;
  if (f->position == N) { f->eof_calls++; return 0; }
  long n = N-f->position;
  if(n>37)n=37;
  *data=input+CH*f->position;
  f->position+=n;
  return n;
}
static void compare_constant(int type, double ratio) {
  SRC_DATA d={0};
  d.data_in=input; d.input_frames=N; d.data_out=reference;
  d.output_frames=CAP; d.src_ratio=ratio; d.end_of_input=1;
  assert(src_simple(&d,type,CH)==0);
  printf("SIMPLE_COUNTS type=%d accepted=%ld generated=%ld\n",type,d.input_frames_used,d.output_frames_gen);
  if (type==SRC_SINC_FASTEST) assert(d.input_frames_used==N);
  else assert(d.input_frames_used>0 && d.input_frames_used<=N);
  assert(d.output_frames_gen>0);
  struct feed f={0}; int error=0;
  SRC_STATE *s=src_callback_new(source,type,CH,&error,&f);
  assert(s && !error);
  long total=0, got=0;
  for(int step=0;step<10000;step++) {
    got=src_callback_read(s,ratio,11,actual+total*CH);
    assert(!src_error(s));
    total+=got;assert(total<CAP);
    if(got==0)break;
  }
  assert(got==0 && f.position==N && f.eof_calls>0);
  assert(total==d.output_frames_gen);
  double energy=0,maxerr=0;
  for(long i=0;i<total*CH;i++) {
    assert(isfinite(actual[i]));
    double e=fabs(actual[i]-reference[i]); if(e>maxerr)maxerr=e;
    energy+=fabs(actual[i]);
  }
  assert(energy>1 && maxerr<2e-6);
  printf("CONST_CALLBACK_OK type=%d ratio=%.2f frames=%ld maxerr=%.3g\n",type,ratio,total,maxerr);
  src_delete(s);
}
static void variable_rate_tail(void) {
  int error=0;
  SRC_STATE *s=src_new(SRC_SINC_FASTEST,CH,&error);
  assert(s && !error);
  long accepted=0,total=0,tail=0;
  int ended=0;
  for(int step=0;step<10000;step++) {
    double ratio=(total<300)?1.0:0.75;
    assert(src_set_ratio(s,ratio)==0);
    long n=N-accepted;if(n>43)n=43;
    SRC_DATA d={0};
    d.data_in=input+accepted*CH;d.input_frames=n;
    d.data_out=actual;d.output_frames=7;
    d.end_of_input=(accepted+n==N);d.src_ratio=ratio;
    assert(src_process(s,&d)==0);
    for(long j=0;j<d.output_frames_gen*CH;j++)assert(isfinite(actual[j]));
    if(accepted==N)tail+=d.output_frames_gen;
    accepted+=d.input_frames_used;total+=d.output_frames_gen;
    if(accepted==N && d.output_frames_gen==0){ended=1;break;}
    assert(d.input_frames_used || d.output_frames_gen);
  }
  assert(ended && accepted==N && total>600 && total<1100 && tail>0);
  SRC_DATA empty={0}; empty.data_in=input+N*CH;empty.data_out=actual;
  empty.output_frames=7;empty.end_of_input=1;empty.src_ratio=.75;
  assert(src_process(s,&empty)==0 && empty.output_frames_gen==0);
  printf("VARIABLE_TAIL_OK accepted=%ld generated=%ld drained=%ld\n",accepted,total,tail);
  assert(src_reset(s)==0);
  SRC_DATA d={0};d.data_in=input;d.input_frames=N;d.data_out=actual;
  d.output_frames=CAP;d.end_of_input=1;d.src_ratio=1.0;
  assert(src_process(s,&d)==0 && d.output_frames_gen==N);
  puts("RESET_EXISTING_OK");
  src_delete(s);
}
int main(void) {
  for(int i=0;i<N;i++) {
    input[CH*i]=(float)(.3*sin(.071*i)+((i==N-1)?0.5:0));
    input[CH*i+1]=(float)(.2*cos(.113*i)-((i==N-3)?0.4:0));
  }
  compare_constant(SRC_SINC_FASTEST,1.25);
  compare_constant(SRC_SINC_FASTEST,.75);
  compare_constant(SRC_SINC_MEDIUM_QUALITY,.75);
  compare_constant(SRC_SINC_BEST_QUALITY,1.25);
  variable_rate_tail();
  return 0;
}
