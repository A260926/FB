#define _BSD_SOURCE 1
#define _DEFAULT_SOURCE 1
#include "internal.h"
#include "log.h"

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

bool unshield_uses_default_io(Unshield* unshield)
{
  return unshield && unshield->io_callbacks &&
    unshield->default_io_callbacks;
}

/**
  Map a whole file read-only. On any failure returns NULL and leaves *mapped
  false so the caller falls back to a regular read.
 */
uint8_t* unshield_map_file(const char* path, size_t* size, bool* mapped)
{
  *mapped = false;

  if (!path || !size || *size == 0)
    return NULL;

#ifndef _WIN32
  {
    int fd = open(path, O_RDONLY);
    struct stat info;
    void* result;

    if (fd < 0)
      return NULL;

    if (fstat(fd, &info) != 0 || info.st_size <= 0 ||
        (unsigned long long)info.st_size > (unsigned long long)SIZE_MAX)
    {
      close(fd);
      return NULL;
    }

    result = mmap(NULL, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);

    if (result == MAP_FAILED)
      return NULL;

    *size = (size_t)info.st_size;
    *mapped = true;
    return result;
  }
#else
  {
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE mapping;
    void* result;

    if (file == INVALID_HANDLE_VALUE)
      return NULL;

    mapping = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!mapping)
    {
      CloseHandle(file);
      return NULL;
    }

    result = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    CloseHandle(file);

    if (!result)
      return NULL;

    *mapped = true;
    return result;
  }
#endif
}

void unshield_unmap_file(uint8_t* data, size_t size)
{
  if (!data)
    return;

#ifndef _WIN32
  munmap(data, size);
#else
  (void)size;
  UnmapViewOfFile(data);
#endif
}
