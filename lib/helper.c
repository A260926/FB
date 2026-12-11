#define _BSD_SOURCE 1
#define _DEFAULT_SOURCE 1
#include "internal.h"
#include "converter.h"
#include "log.h"
#include <sys/types.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <limits.h>

#ifdef _WIN32
  #define realpath(N,R) _fullpath((R),(N),_MAX_PATH)
  #include <direct.h>
  #ifndef PATH_MAX
    #define PATH_MAX _MAX_PATH
  #endif
#else
  #include <limits.h>
#endif

#define VERBOSE 0

#if defined(_MSC_VER)
  #define snprintf _snprintf
  #define vsnprintf _vsnprintf
  #define strcasecmp _stricmp
  #define strncasecmp _strnicmp
#endif

long int unshield_get_path_max(Unshield* unshield)
{
#ifdef PATH_MAX
    (void)unshield;
    return PATH_MAX;
#else
    long int path_max = pathconf(unshield->filename_pattern, _PC_PATH_MAX);
    if (path_max <= 0)
      path_max = 4096;
    return path_max;
#endif
}

char *unshield_get_base_directory_name(Unshield *unshield) {
    long int path_max = unshield_get_path_max(unshield);
    char *p = unshield_get_last_path_separator(unshield->filename_pattern);
    char *dirname = malloc(path_max);

    if (!dirname)
        return NULL;

    if (p) {
        size_t prefix_length = (size_t)(p - unshield->filename_pattern);

        if (prefix_length >= (size_t)path_max)
            prefix_length = (size_t)path_max - 1;

        strncpy(dirname, unshield->filename_pattern, prefix_length);
        dirname[prefix_length] = 0;
    } else
        strcpy(dirname, ".");

    return dirname;
}


static char* get_filename(Unshield* unshield, int index, const char* suffix) {
    if (unshield && unshield->filename_pattern)
    {
        long path_max = unshield_get_path_max(unshield);
        char* filename  = malloc(path_max);

        if (filename == NULL) {
            unshield_error("Unable to allocate memory.\n");
            return NULL;
        }

        if (snprintf(filename, path_max, unshield->filename_pattern, index, suffix) >= path_max) {
            unshield_error("Pathname exceeds system limits.\n");
            free(filename);
            return NULL;
        }

        return filename;
    }

    return NULL;
}

/**
  Find the real on-disk name of a cabinet/header volume, trying an exact match
  first and then a case insensitive match in its directory. The caller owns the
  returned string.
 */
char* unshield_resolve_input_path(Unshield* unshield, int index, const char* suffix)
{
  char* filename = NULL;
  char* dirname = NULL;
  char* result = NULL;
  char* q;
  struct dirent* dent = NULL;
  DIR* sourcedir = NULL;
  long int path_max;

  if (!unshield || !unshield->filename_pattern)
    return NULL;

  path_max = unshield_get_path_max(unshield);
  filename = get_filename(unshield, index, suffix);
  if (!filename)
    return NULL;

  dirname = unshield_get_base_directory_name(unshield);
  if (!dirname)
    goto exit;

  q = unshield_get_last_path_separator(filename);
  if (q)
    q++;
  else
    q = filename;

  sourcedir = unshield_opendir(unshield, dirname);
  /* Search for the file, case independent */
  if (sourcedir)
  {
    for (dent = unshield_readdir(unshield, sourcedir); dent;
         dent = unshield_readdir(unshield, sourcedir))
    {
      if (!strcasecmp(q, dent->d_name))
        break;
    }

    if (dent == NULL)
    {
      unshield_trace("File %s not found even case insensitive\n", filename);
      goto exit;
    }

    if (snprintf(filename, path_max, "%s/%s", dirname, dent->d_name) >= path_max)
    {
      unshield_error("Pathname exceeds system limits.\n");
      goto exit;
    }
  }
  else
    unshield_trace("Could not open directory %s error %s\n", dirname, strerror(errno));

  result = strdup(filename);

exit:
  if (sourcedir)
    unshield_closedir(unshield, sourcedir);
  free(filename);
  free(dirname);
  return result;
}

FILE* unshield_fopen_for_reading(Unshield* unshield, int index, const char* suffix)
{
  FILE* result = NULL;
  char* filename = unshield_resolve_input_path(unshield, index, suffix);

  if (!filename)
    return NULL;

#if VERBOSE
  unshield_trace("Opening file '%s'", filename);
#endif
  result = unshield_fopen(unshield, filename, "rb");
  free(filename);
  return result;
}

long long unshield_fsize(Unshield* unshield, FILE* file)
{
  long long result;
  long long previous = unshield_ftell(unshield, file);

  if (previous < 0)
    return -1;

  if (unshield_fseek(unshield, file, 0L, SEEK_END) != 0)
    return -1;

  result = unshield_ftell(unshield, file);

  if (unshield_fseek(unshield, file, (long)previous, SEEK_SET) != 0)
    return -1;

  return result;
}

bool unshield_read_common_header(uint8_t** buffer, CommonHeader* common)
{
  uint8_t* p = *buffer;
  common->signature              = READ_UINT32(p); p += 4;

  if (CAB_SIGNATURE != common->signature)
  {
    unshield_error("Invalid file signature");

    if (MSCF_SIGNATURE == common->signature)
      unshield_warning("Found Microsoft Cabinet header. Use cabextract (https://www.cabextract.org.uk/) to unpack this file.");

    return false;
  }

  common->version                = READ_UINT32(p); p += 4;
  common->volume_info            = READ_UINT32(p); p += 4;
  common->cab_descriptor_offset  = READ_UINT32(p); p += 4;
  common->cab_descriptor_size    = READ_UINT32(p); p += 4;

#if VERBOSE
  unshield_trace("Common header: %08x %08x %08x %08x",
      common->version,
      common->volume_info,
      common->cab_descriptor_offset,
      common->cab_descriptor_size);
#endif

  *buffer = p;
  return true;
}

bool unshield_header_check(Header* header, uint64_t absolute_offset, uint64_t length)
{
  if (!header || !header->data)
    return false;

  if (absolute_offset > header->size)
    return false;

  return length <= (uint64_t)header->size - absolute_offset;
}

/**
  Get pointer at cab descriptor + offset, verifying that at least `length`
  bytes are available.
 */
uint8_t* unshield_header_check_buffer(Header* header, uint64_t absolute_offset, uint64_t length)
{
  if (!unshield_header_check(header, absolute_offset, length))
    return NULL;

  return header->data + absolute_offset;
}

/**
  Get pointer at cab descriptor + offset
 */
uint8_t* unshield_header_get_buffer(Header* header, uint32_t offset)
{
  if (!header || offset == 0)
    return NULL;

  return unshield_header_check_buffer(header,
      (uint64_t)header->common.cab_descriptor_offset + offset, 1);
}

/**
 Returns the last path separator in a filesystem path
 */
char *unshield_get_last_path_separator(char *path)
{
  char *p;

  if (!path)
    return NULL;

  p = strrchr(path, '/');

#ifdef WIN32
  {
    char *pbs = strrchr(path, '\\');

    if (NULL != pbs && (NULL == p || pbs > p))
      return pbs;
  }
#endif

  return p;
}

static int unshield_strlen_utf16_bounded(const uint16_t* utf16, size_t max_units)
{
  size_t i;

  for (i = 0; i < max_units; i++)
  {
    if (!utf16[i])
      return (int)i;
  }

  return -1;
}


static StringBuffer* unshield_add_string_buffer(Header* header)
{
  StringBuffer* result = NEW1(StringBuffer);

  if (!result)
    return NULL;

  result->next = header->string_buffer;
  header->string_buffer = result;
  return result;
}


static const char* unshield_utf16_to_utf8(Header* header, const uint16_t* utf16, size_t max_units)
{
  StringBuffer* string_buffer;
  int length;
  size_t buffer_size;
  char* target;

  length = unshield_strlen_utf16_bounded(utf16, max_units);
  if (length < 0)
  {
    unshield_error("Unterminated UTF-16 string in header");
    return NULL;
  }

  string_buffer = unshield_add_string_buffer(header);
  if (!string_buffer)
    return NULL;

  buffer_size = 3 * (size_t)length + 1;
  target = string_buffer->string = NEW(char, buffer_size);
  if (!target)
    return NULL;

  utf16_to_utf8(
      utf16, (size_t)length + 1,
      (utf8_t*)target, buffer_size);
  return string_buffer->string;
}

bool unshield_header_string_is_valid(Header* header, const void* buffer)
{
  const uint8_t* p = buffer;
  uint64_t absolute_offset;
  uint64_t available;
  int major;

  if (!header || !header->data || !buffer)
    return false;

  if (p < header->data)
    return false;

  absolute_offset = (uint64_t)(p - header->data);
  if (absolute_offset >= header->size)
    return false;

  available = (uint64_t)header->size - absolute_offset;
  major = header->major_version >= 17;

  if (major)
  {
    uint64_t max_units = available / 2;
    if (max_units > UNSHIELD_MAX_STRING_LENGTH)
      max_units = UNSHIELD_MAX_STRING_LENGTH;

    return unshield_strlen_utf16_bounded((const uint16_t*)buffer, (size_t)max_units) >= 0;
  }
  else
  {
    uint64_t max_bytes = available;
    if (max_bytes > UNSHIELD_MAX_STRING_LENGTH)
      max_bytes = UNSHIELD_MAX_STRING_LENGTH;

    return memchr(buffer, 0, (size_t)max_bytes) != NULL;
  }
}

const char* unshield_get_utf8_string(Header* header, const void* buffer)
{
  if (!header || !buffer)
    return NULL;

  if (!unshield_header_string_is_valid(header, buffer))
  {
    unshield_error("Invalid string in header");
    return NULL;
  }

  if (header->major_version >= 17)
  {
    uint64_t absolute_offset = (uint64_t)((const uint8_t*)buffer - header->data);
    uint64_t available = (uint64_t)header->size - absolute_offset;
    uint64_t max_units = available / 2;

    if (max_units > UNSHIELD_MAX_STRING_LENGTH)
      max_units = UNSHIELD_MAX_STRING_LENGTH;

    return unshield_utf16_to_utf8(header, (const uint16_t*)buffer, (size_t)max_units);
  }
  else
  {
    return (const char*)buffer;
  }
}

/**
  Get string at cab descriptor offset + string offset
 */
const char* unshield_header_get_string(Header* header, uint32_t offset)
{
  return unshield_get_utf8_string(header, unshield_header_get_buffer(header, offset));
}

/**
  Get string at an absolute offset in header->data
 */
const char* unshield_header_get_string_at(Header* header, uint64_t absolute_offset)
{
  if (!unshield_header_check(header, absolute_offset, 1))
    return NULL;

  return unshield_get_utf8_string(header, header->data + absolute_offset);
}
