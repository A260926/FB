#include <ck_hp.h>
#include <assert.h>
#include <stdio.h>
struct object { ck_hp_hazard_t hazard; unsigned value; };
static struct object item;
static unsigned destroyed;
static void destroy(void *p) { assert(p==&item); ++destroyed; }
int main(void) {
  ck_hp_t hp;
  ck_hp_record_t reader,writer;
  void *reader_slots[1],*writer_slots[1];
  item.value=42;
  ck_hp_init(&hp,1,1,destroy);
  ck_hp_register(&hp,&reader,reader_slots);
  ck_hp_register(&hp,&writer,writer_slots);
  ck_hp_set_fence(&reader,0,&item);
  ck_hp_free(&writer,&item.hazard,&item,&item);
  ck_hp_reclaim(&writer);
  assert(destroyed==0 && writer.n_pending==1 && item.value==42);
  printf("CK_HP_BASELINE protected=1 destroyed=%u pending=%u value=%u\n",destroyed,writer.n_pending,item.value);
  ck_hp_set_fence(&reader,0,NULL);
  ck_hp_reclaim(&writer);
  assert(destroyed==1 && writer.n_pending==0 && writer.n_reclamations==1);
  printf("CK_HP_BASELINE protected=0 destroyed=%u pending=%u reclaimed=%llu\n",destroyed,writer.n_pending,(unsigned long long)writer.n_reclamations);
  ck_hp_reclaim(&writer);assert(destroyed==1);
  ck_hp_unregister(&reader);ck_hp_unregister(&writer);
  ck_hp_record_t *recycled=ck_hp_recycle(&hp);
  assert(recycled && recycled->state==CK_HP_USED);
  printf("CK_HP_BASELINE recycle=1 destroyed=%u\n",destroyed);
  ck_hp_unregister(recycled);
  return 0;
}
