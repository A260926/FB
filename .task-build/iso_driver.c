#include <stdio.h>
#include "task_support/check.h"
int task_check(int value, const char* expr, const char* file, int line)
{
	if (!value) fprintf(stderr, "FAIL %s:%d %s\n", file, line, expr);
	return value;
}
#include "../tests/sweep_rmf_task.c"
int main(void){
	int rc = case_swept_differentials();
	printf("swept returned %d\n", rc);
	return 0;
}
