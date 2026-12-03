#include <stdio.h>
#include <string.h>
#include <tre/tre.h>
#include <tre/memo.h>
static void old(const char*pat,const unsigned char*in,size_t n,int cf,int ef){
  regex_t re; regmatch_t m[16];
  if(tre_regcomp(&re,pat,cf)!=REG_OK){printf("OLD COMPILE FAIL [%s]\n",pat);return;}
  int rc=tre_regnexecb(&re,(const char*)in,n,16,m,REG_BACKTRACKING_MATCHER|ef);
  printf("OLD [%s] n=%zu cf=%d ef=%d rc=%d",pat,n,cf,ef,rc);
  if(rc==0) for(int i=0;i<4;i++) printf(" m%d=[%ld,%ld)",i,(long)m[i].rm_so,(long)m[i].rm_eo);
  putchar('\n'); tre_regfree(&re);
}
int main(void){
  unsigned char aaa[4]={'a','a','a','a'};
  unsigned char aa[2]={'a','a'};
  unsigned char aab[3]={'a','a','b'};
  unsigned char nul3[3]={'a',0,'b'};
  unsigned char nul4[4]={'a',0,'a',0};
  old("^(a)(b?)\\2$",(unsigned char*)"aa",2,REG_EXTENDED,0);
  old("^(a)(b?)\\2$",(unsigned char*)"ab",2,REG_EXTENDED,0);
  old("^(a)(b)\\2$",(unsigned char*)"ab",2,REG_EXTENDED,0);
  old("^(a)(b)\\2$",(unsigned char*)"aa",2,REG_EXTENDED,0);
  old("^(a*)\\1\\1$",aaa,4,REG_EXTENDED,0);
  old("^([ab])\\1+$",(unsigned char*)"aaa",3,REG_EXTENDED,0);
  old("^(a)?\\1$",aa,2,REG_EXTENDED,0);
  old("^(a)?\\1$",(unsigned char*)"",0,REG_EXTENDED,0);
  old("^a.b$",nul3,3,REG_EXTENDED,0);
  old("^a.*$",nul4,4,REG_EXTENDED,0);
  /* embedded NUL in pattern via regncompb */
  { regex_t re; const char p[3]={'a',0,'b'};
    int rc=tre_regncompb(&re,p,3,REG_EXTENDED);
    printf("regncompb embedded-nul rc=%d re_nsub=%zu\n",rc,re.re_nsub);
    if(rc==REG_OK){ regmatch_t m[4]; int r2=tre_regnexecb(&re,"a\000b",3,4,m,REG_BACKTRACKING_MATCHER);
      printf("  exec rc=%d m0=[%ld,%ld)\n",r2,(long)m[0].rm_so,(long)m[0].rm_eo); tre_regfree(&re);} }
  /* REG_NOSUB compile of backref */
  { regex_t re; if(tre_regcomp(&re,"^(a)\\1$",REG_EXTENDED|REG_NOSUB)==REG_OK){
      regmatch_t m[2]; int r1=tre_regnexecb(&re,"aa",2,0,NULL,REG_BACKTRACKING_MATCHER);
      printf("NOSUB old nmatch0 rc=%d\n",r1);
      tre_memo_stats st; int r2=tre_regnexec_memo(&re,"aa",2,0,NULL,0,16,&st);
      printf("NOSUB memo nmatch0 rc=%d vis=%llu\n",r2,(unsigned long long)st.state_visits);
      tre_regfree(&re);} }
  return 0;
}
