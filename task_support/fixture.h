#ifndef TASK_FIXTURE_H
#define TASK_FIXTURE_H
#include "libtta.h"
struct file_io {TTA_io_callback cb;FILE *f;};
void fixture_io(struct file_io *io,FILE *f);
int fixture_write(FILE *f,unsigned rate,unsigned frames,unsigned nch,unsigned bps,uint8_t **raw,uint32_t *bytes);
#endif
