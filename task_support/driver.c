/*
Copyright (c) 2024. The YARA Authors. All Rights Reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

// Test driver: runs the contiguous-mode contract cases through the shared
// task_support/check.h harness. The cases live in
// tests/contiguous_scan_contract.c (a separate translation unit exposing
// task_cases / task_case_count) and contain no main().

#include <stdio.h>
#include <string.h>

#include <yara.h>

#include "check.h"

// Implementation of the assertion primitive declared in check.h. A failed
// check prints the failing expression and its location and makes the current
// case return non-zero through the TASK_CHECK macro. Every evaluation
// (passing or failing) increments the running check counter so the per-group
// summary can report how many TASK_CHECK assertions were exercised.
static unsigned total_checks = 0;

int task_check(int value, const char* expr, const char* file, int line)
{
  total_checks++;
  if (!value)
    fprintf(stderr, "  TASK_CHECK failed: %s (%s:%d)\n", expr, file, line);
  return value;
}

int main(void)
{
  if (yr_initialize() != ERROR_SUCCESS)
  {
    fprintf(stderr, "yr_initialize failed\n");
    return 1;
  }

  int failures = 0;

  // Run the cases group by group so each "GROUP ... cases=.. checks=..
  // COMPLETE" summary can report how many TASK_CHECK assertions that group
  // exercised. The summary is printed after the group's cases run.
  size_t i = 0;
  while (i < task_case_count)
  {
    const char* group = task_cases[i].group;
    size_t begin = i;
    while (i < task_case_count &&
           strcmp(task_cases[i].group, group) == 0)
      ++i;
    size_t group_cases = i - begin;

    unsigned checks_before = total_checks;
    for (size_t k = begin; k < i; ++k)
    {
      int rc = task_cases[k].run();
      if (rc != 0)
      {
        fprintf(
            stderr,
            "FAIL %s %s (returned %d)\n",
            task_cases[k].group,
            task_cases[k].name,
            rc);
        failures++;
      }
    }
    unsigned group_checks = total_checks - checks_before;

    printf(
        "GROUP %s cases=%zu checks=%u COMPLETE\n",
        group,
        group_cases,
        group_checks);
  }

  yr_finalize();

  if (failures != 0)
  {
    fprintf(stderr, "%zu case(s) failed\n", (size_t) failures);
    return 1;
  }

  printf("TARGET_COMPLETE cases=%zu\n", task_case_count);
  return 0;
}
