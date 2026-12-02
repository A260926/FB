#include "y262.h"
int main(int argc, char**argv){ (void)argc; (void)argv; printf("fps30=%d fps1=%d\n", y262_timecode_frames_per_second(30), y262_timecode_frames_per_second(1)); return 0; }
