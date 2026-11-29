/* Test-side scalar reconstruction; no search or encoder implementation. */
#ifndef TASK_LSF_REFERENCE_H
#define TASK_LSF_REFERENCE_H
#include <stdint.h>
void task_lsf_parameters(const uint8_t bs[10],uint16_t p[4]);
void task_lsf_analysis(const int16_t lsp[10],int16_t lsf[10],uint16_t w[10]);
uint64_t task_lsf_cost(const uint16_t p[4],const int16_t history[4][10],
 const int16_t lsf[10],const uint16_t w[10],int16_t residual[10],int16_t stable[10]);
#endif
