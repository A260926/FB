#include <stdio.h>
#include <string.h>

#include "../task_support/check.h"

// Provided by test/extract_scene_target.cpp
extern const struct task_case task_cases[];
extern const size_t task_case_count;

unsigned task_check_count;

int task_check(int value, const char *expr, const char *file, int line)
{
	if (!value) {
		fprintf(stderr, "TASK_CHECK failed: %s (%s:%d)\n", expr, file, line);
		return 0;
	}
	task_check_count++;
	return 1;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);

	unsigned total_checks = 0, total_failures = 0;
	const char *current_group = "";
	unsigned group_cases = 0;
	unsigned group_checks = 0;

	for (size_t i = 0; i < task_case_count; i++) {
		const struct task_case *tc = &task_cases[i];
		if (strcmp(tc->group, current_group) != 0) {
			if (group_cases) {
				printf("GROUP %s cases=%u checks=%u COMPLETE\n",
					current_group, group_cases, group_checks);
			}
			current_group = tc->group;
			group_cases = 0;
			group_checks = 0;
		}

		task_check_count = 0;
		int ok = tc->run();
		printf("CASE %s %s\n", tc->group, tc->name);
		if (!ok) {
			total_failures++;
			printf("FAIL %s/%s\n", tc->group, tc->name);
		}
		group_cases++;
		group_checks += task_check_count;
		total_checks += task_check_count;
	}
	if (group_cases) {
		printf("GROUP %s cases=%u checks=%u COMPLETE\n",
			current_group, group_cases, group_checks);
	}

	printf("TOTAL cases=%zu checks=%u failures=%u\n",
		task_case_count, total_checks, total_failures);
	if (total_failures == 0) {
		printf("TARGET_COMPLETE cases=%zu\n", task_case_count);
	}
	return total_failures == 0 ? 0 : 1;
}
