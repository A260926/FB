#include "task_support/headless.h"
static void emit(int x,int y,int z,int w,void *m) { map_set(m,x,y,z,w); }
int main(void) {
    Map terrain; map_alloc(&terrain,-1,0,-1,0x7fff);
    create_world(0,0,emit,&terrain);
    if(terrain.size<1000 || !map_get(&terrain,0,0,0))return 1;
    printf("WORLD_GENERATED entries=%u ground=%d\n",terrain.size,map_get(&terrain,0,0,0));
    map_free(&terrain);
    Map blocks; map_alloc(&blocks,-1,0,-1,15);
    map_set(&blocks,2,20,2,STONE);
    WorkerItem item={0}; item.block_maps[1][1]=&blocks;
    compute_chunk(&item);
    if(item.faces!=6 || item.miny!=20 || item.maxy!=20 || !item.data)return 2;
    for(int i=0;i<360;i++)if(!isfinite(item.data[i]))return 3;
    printf("MESH_SINGLE faces=%d finite=360\n",item.faces);free(item.data);
    map_set(&blocks,3,20,2,STONE);compute_chunk(&item);
    if(item.faces!=10)return 4;
    printf("MESH_PAIR faces=%d\n",item.faces);free(item.data);map_free(&blocks);
    if(!is_transparent(GLASS)||!is_transparent(TALL_GRASS)||is_transparent(STONE))return 5;
    float planes[6][4]={{0}};
    if(!chunk_visible(planes,0,0,0,256))return 6;
    planes[0][0]=1;planes[0][3]=-100;
    if(chunk_visible(planes,0,0,0,256))return 7;
    puts("LEGACY_TRANSPARENCY_AND_FRUSTUM_OK");
    return 0;
}
