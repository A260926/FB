// Reports open/unpack result and unpack CPU time for each RAW file given.
#include "libraw/libraw.h"
#include <stdio.h>
#include <sys/resource.h>

static double cpu_ms()
{
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  return ru.ru_utime.tv_sec * 1e3 + ru.ru_utime.tv_usec / 1e3 +
         ru.ru_stime.tv_sec * 1e3 + ru.ru_stime.tv_usec / 1e3;
}

int main(int ac, char *av[])
{
  for (int i = 1; i < ac; i++)
  {
    LibRaw lr;
    int ret = lr.open_file(av[i]);
    if (ret != LIBRAW_SUCCESS)
    {
      printf("%-28s open: %s\n", av[i], libraw_strerror(ret));
      continue;
    }
    double t0 = cpu_ms();
    ret = lr.unpack();
    double dt = cpu_ms() - t0;
    printf("%-28s %5ux%-5u unpack: %-24s %9.1f ms CPU\n", av[i],
           lr.imgdata.sizes.raw_width, lr.imgdata.sizes.raw_height,
           libraw_strerror(ret), dt);
  }
  return 0;
}
