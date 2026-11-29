#include <stdio.h>
int test_147_frames_main(void);
int test_152_sweep_derivatives_main(void);
int main(void){
	int a = test_147_frames_main();
	printf("147 -> %d\n", a);
	int b = test_152_sweep_derivatives_main();
	printf("152 -> %d\n", b);
	return a | b;
}
