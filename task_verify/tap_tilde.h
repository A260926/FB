#ifndef TASK_VERIFY_TAP_TILDE_H
#define TASK_VERIFY_TAP_TILDE_H
#include "m_pd.h"

typedef struct _taprec
{
    int id;
    int serial;
    int phase;
    int n;
    t_float sr;
    int overlap;
    double host_ms;
    double host_timeunits;
    double map_dt_ms;
    double map_origin_ms;
    int map_valid;
    t_sample *data;
} t_taprec;

typedef struct _taplog
{
    int nrec;
    int cap;
    t_taprec *rec;
} t_taplog;

extern t_taplog tap_log;
extern int tap_current_phase;

void tap_setup(void);
void tap_reset(void);

#endif
