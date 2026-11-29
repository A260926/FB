#include "task_support/headless.h"
Model model;
Model *g = &model;
int headless_draw_count, headless_draw_p[MAX_CHUNKS], headless_draw_q[MAX_CHUNKS];
unsigned headless_upload_count;
void headless_reset_draws(void) { headless_draw_count=0; }
double glfwGetTime(void) { return 0.5; }
void ensure_chunks(Player *p) { (void)p; }
void draw_chunk(Attrib *a,Chunk *c) { (void)a; if(headless_draw_count>=MAX_CHUNKS)abort(); headless_draw_p[headless_draw_count]=c->p;headless_draw_q[headless_draw_count++]=c->q; }
void gen_sign_buffer(Chunk *c) { (void)c; }
void request_chunk(int p,int q) { (void)p;(void)q; }
void db_insert_block(int p,int q,int x,int y,int z,int w) {(void)p;(void)q;(void)x;(void)y;(void)z;(void)w;}
void unset_sign(int x,int y,int z) {(void)x;(void)y;(void)z;}
void set_light(int p,int q,int x,int y,int z,int w) {(void)p;(void)q;(void)x;(void)y;(void)z;(void)w;}
void client_block(int x,int y,int z,int w) {(void)x;(void)y;(void)z;(void)w;}
int mtx_lock(mtx_t *m) { (void)m;return thrd_success; }
int mtx_unlock(mtx_t *m) { (void)m;return thrd_success; }
GLfloat *malloc_faces(int components,int faces) { return calloc((size_t)6*components*faces,sizeof(GLfloat)); }
void del_buffer(GLuint b) { (void)b; }
GLuint gen_faces(int components,int faces,GLfloat *data) { (void)components;(void)faces;free(data);return ++headless_upload_count; }
#include ".task-build/core.inc"
