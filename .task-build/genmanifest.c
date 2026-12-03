#include <stdio.h>
int task_check(int v,const char*e,const char*f,int l){return v;}
#include "tests/partition_cases.c"
int main(void){
    PcBuf init = pc_initial(0,1,1,0);
    FILE*f=fopen(".task-build/mf/initial.264","wb"); fwrite(init.p,1,init.len,f); fclose(f);
    PcMb m; PcSlice sl; PcPic pic;
    pc_simple_p_mb(&m,1);
    memset(&sl,0,sizeof sl); memset(&pic,0,sizeof pic);
    PcMb* mbs[1]={&m}; sl.first=0; sl.count=1; sl.sliceType=P_SLICE; sl.frameNum=1; sl.deblockIdc=1; sl.mbs=mbs;
    if(pc_build(&pic,&sl,1,1)!=0) return 1;
    FILE*mf=fopen(".task-build/mf/manifest.txt","w");
    for(u32 i=0;i<pic.nParts;i++){
        char path[256]; snprintf(path,sizeof path,".task-build/mf/p%u.nal",i);
        FILE*nf=fopen(path,"wb"); fwrite(pic.part[i].nal.p,1,pic.part[i].nal.len,nf); fclose(nf);
        fprintf(mf,"7 7 %s\n",path);
    }
    fclose(mf);
    printf("generated %u parts\n",pic.nParts);
    return 0;
}
