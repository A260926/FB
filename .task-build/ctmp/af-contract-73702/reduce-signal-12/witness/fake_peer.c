#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
int main(int argc, char **argv) {
  const char *mode = getenv("AF_FAULT_MODE");
  const char *id = getenv("AF_FAULT_ID");
  const char *cat = getenv("AF_FAULT_CAT");
  const char *sigS = getenv("AF_FAULT_SIG");
  int sig = sigS ? atoi(sigS) : 11;
  (void)argc; (void)argv;
  printf("AFREPORT 1\nAFCASE fake-peer\n");
  fflush(stdout);
  if (mode && !strcmp(mode, "signal")) { raise(sig); _exit(1); }
  if (mode && !strcmp(mode, "field")) {
    printf("AFDIFF category=%s dir=call id=%s path=%s "
           "want=0123456789abcdef got=fedcba9876543210\n",
           cat ? cat : "ret", id ? id : "UNKNOWN",
           id ? id : "UNKNOWN");
    printf("AFOKDIR dir=call checks=1\nAFDONE checks=1\n");
    return 0;
  }
  printf("AFOKDIR dir=call checks=0\nAFDONE checks=0\n");
  return 0;
}
