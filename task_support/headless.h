#ifndef CRAFT_HEADLESS_H
#define CRAFT_HEADLESS_H
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include "util.h"
#include "map.h"
#include "cube.h"
#include "matrix.h"
#include "noise.h"
#include "sign.h"
#include "tinycthread.h"
#include "world.h"
#include "item.h"
#if defined(TASK_TARGET) || defined(TASK_WITH_VISIBILITY)
#include "visibility.h"
#endif
#include ".task-build/types.h"
extern Model model;
extern Model *g;
extern int headless_draw_count, headless_draw_p[MAX_CHUNKS], headless_draw_q[MAX_CHUNKS];
extern unsigned headless_upload_count;
void headless_reset_draws(void);
int chunked(float x);
float time_of_day(void);
float get_daylight(void);
Chunk *find_chunk(int p,int q);
int chunk_distance(Chunk *,int,int);
int chunk_visible(float planes[6][4],int,int,int,int);
int has_lights(Chunk *);
void dirty_chunk(Chunk *);
void compute_chunk(WorkerItem *);
void generate_chunk(Chunk *,WorkerItem *);
void gen_chunk_buffer(Chunk *);
void check_workers(void);
void delete_chunks(void);
void delete_all_chunks(void);
int render_chunks(Attrib *,Player *);
void _set_block(int,int,int,int,int,int,int);
void set_block(int,int,int,int);
/* Peripheral stubs: no worker launch, DB/network, GL upload or device draw. */
void ensure_chunks(Player *);
void draw_chunk(Attrib *,Chunk *);
void gen_sign_buffer(Chunk *);
void request_chunk(int,int);
void db_insert_block(int,int,int,int,int,int);
void unset_sign(int,int,int);
void set_light(int,int,int,int,int,int);
void client_block(int,int,int,int);
#endif
