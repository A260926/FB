#define _BSD_SOURCE 1
#define _DEFAULT_SOURCE 1
#include "internal.h"
#include "log.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#ifdef _WIN32
  #define unshield_native_fseek _fseeki64
  #define unshield_native_ftell _ftelli64
#else
  #define unshield_native_fseek fseek
  #define unshield_native_ftell ftell
#endif

void unshield_set_log_level(int level)
{
  _unshield_set_log_level(level);
}

void *unshield_default_fopen(const char *filename, const char *modes, void *userdata)
{
  (void)userdata;
  return fopen(filename, modes);
}

int unshield_default_fseek(void *file, long int offset, int whence, void *userdata)
{
  (void)userdata;
  return unshield_native_fseek(file, offset, whence);
}

long int unshield_default_ftell(void *file, void *userdata)
{
  (void)userdata;
  return unshield_native_ftell(file);
}

size_t unshield_default_fread(void *ptr, size_t size, size_t n, void *file, void *userdata)
{
  (void)userdata;
  return fread(ptr, size, n, file);
}

size_t unshield_default_fwrite(const void *ptr, size_t size, size_t n, void *file, void *userdata)
{
  (void)userdata;
  return fwrite(ptr, size, n, file);
}

int unshield_default_fclose(void *file, void *userdata)
{
  (void)userdata;
  return fclose(file);
}

void *unshield_default_opendir(const char *name, void *userdata)
{
  (void)userdata;
  return opendir(name);
}

int unshield_default_closedir(void *dir, void *userdata)
{
  (void)userdata;
  return closedir(dir);
}

struct dirent* unshield_default_readdir(void *dir, void *userdata)
{
  (void)userdata;
  return readdir(dir);
}

static UnshieldIoCallbacks unshield_default_io_callbacks = {
  .fopen = unshield_default_fopen,
  .fseek = unshield_default_fseek,
  .ftell = unshield_default_ftell,
  .fread = unshield_default_fread,
  .fwrite = unshield_default_fwrite,
  .fclose = unshield_default_fclose,
  .opendir = unshield_default_opendir,
  .closedir = unshield_default_closedir,
  .readdir = unshield_default_readdir,
};

/**
  Create filename pattern used by unshield_fopen_for_reading()
 */
static bool unshield_create_filename_pattern(Unshield* unshield, const char* filename)/*{{{*/
{
  /* 
     TODO
     Correct his function so that it handles filenames with more than one dot ('.')! 
   */
  
  if (unshield && filename)
  {
    char pattern[256];
    char* prefix = strdup(filename);
    char* p = unshield_get_last_path_separator(prefix);
    if (!p)
      p = prefix;

    for (; *p != '\0'; p++)
    {
      if ('.' == *p || isdigit(*p))
      {
        *p = '\0';
        break;
      }
    }

    snprintf(pattern, sizeof(pattern), "%s%%i.%%s", prefix);
    free(prefix);

    FREE(unshield->filename_pattern);
    unshield->filename_pattern = strdup(pattern);
    return true;
  }
  else
    return false;
}/*}}}*/

static bool unshield_get_common_header(Header* header)
{
  uint8_t* p = header->data;
  return unshield_read_common_header(&p, &header->common);
}

static bool unshield_get_cab_descriptor(Header* header)
{
  if (header->common.cab_descriptor_size)
  {
    uint64_t descriptor_offset = header->common.cab_descriptor_offset;
    uint8_t* p;
    int i;

    /* The whole fixed part of the descriptor is 0x276 bytes: the fields read
       below plus the file group and component offset tables. */
    if (!unshield_header_check(header, descriptor_offset, 0x276))
    {
      unshield_error("CAB descriptor (offset 0x%lx, size %lu) is out of bounds "
          "for header of %lu bytes",
          (unsigned long)descriptor_offset,
          (unsigned long)header->common.cab_descriptor_size,
          (unsigned long)header->size);
      return false;
    }

    p = header->data + descriptor_offset;

    p += 0xc;
    header->cab.file_table_offset   = READ_UINT32(p); p += 4;
    p += 4;
    header->cab.file_table_size     = READ_UINT32(p); p += 4;
    header->cab.file_table_size2    = READ_UINT32(p); p += 4;
    header->cab.directory_count     = READ_UINT32(p); p += 4;
    p += 8;
    header->cab.file_count          = READ_UINT32(p); p += 4;
    header->cab.file_table_offset2  = READ_UINT32(p); p += 4;

    UNSHIELD_ASSERT((p - (header->data + header->common.cab_descriptor_offset)) == 0x30);

    if (header->cab.file_table_size != header->cab.file_table_size2)
      unshield_warning("File table sizes do not match");

    unshield_trace("Cabinet descriptor: %08x %08x %08x %08x",
        header->cab.file_table_offset,
        header->cab.file_table_size,
        header->cab.file_table_size2,
        header->cab.file_table_offset2
        );

    unshield_trace("Directory count: %i", header->cab.directory_count);
    unshield_trace("File count: %i", header->cab.file_count);

    p += 0xe;

    for (i = 0; i < MAX_FILE_GROUP_COUNT; i++)
    {
      header->cab.file_group_offsets[i] = READ_UINT32(p); p += 4;
    }

    for (i = 0; i < MAX_COMPONENT_COUNT; i++)
    {
      header->cab.component_offsets[i] = READ_UINT32(p); p += 4;
    }

    return true;
  }
  else
  {
    unshield_error("No CAB descriptor available!");
    return false;
  }
}

static bool unshield_get_file_table(Header* header)
{
  uint64_t start = (uint64_t)header->common.cab_descriptor_offset +
                   (uint64_t)header->cab.file_table_offset;
  uint64_t count = (uint64_t)header->cab.directory_count +
                   (uint64_t)header->cab.file_count;
  uint64_t bytes;
  uint8_t* p;
  uint64_t i;

  if (count == 0)
  {
    unshield_error("File table is empty");
    return false;
  }

  if (count > UNSHIELD_MAX_FILE_COUNT)
  {
    unshield_error("File table claims %lu entries, which is implausible",
        (unsigned long)count);
    return false;
  }

  /* The file table is an array of 32 bit offsets, one per directory and one
     per file. Refuse to even try if arithmetic would overflow. */
  if (count > (uint64_t)-1 / sizeof(uint32_t))
  {
    unshield_error("File table size overflows");
    return false;
  }

  bytes = count * (uint64_t)sizeof(uint32_t);

  if (!unshield_header_check(header, start, bytes))
  {
    unshield_error("File table (offset %lu, %lu bytes) is out of bounds "
        "for header of %lu bytes",
        (unsigned long)start, (unsigned long)bytes,
        (unsigned long)header->size);
    return false;
  }

  p = header->data + start;

  header->file_table = calloc((size_t)count, sizeof(uint32_t));
  if (!header->file_table)
  {
    unshield_error("Failed to allocate file table");
    return false;
  }

  header->file_table_count = count;

  for (i = 0; i < count; i++)
  {
    header->file_table[i] = READ_UINT32(p); p += 4;
  }

  return true;
}

/* Maximum size of a single offset list (file group or component) entry. */
#define OFFSET_LIST_SIZE 12

/*
   Walk the offset list that starts at `list_offset` (relative to the CAB
   descriptor), invoking the callback for every entry. The list is a singly
   linked chain of {name_offset, descriptor_offset, next_offset} records; all
   offsets are relative to the CAB descriptor. A corrupt chain could loop or
   point anywhere, so both the record and a hard entry bound are enforced.
 */
static bool unshield_walk_offset_list(Header* header, uint32_t list_offset,
    bool (*callback)(Header*, uint32_t, void*), void* userdata,
    int limit, const char* what)
{
  uint32_t next = list_offset;
  int visited = 0;

  while (next)
  {
    uint64_t absolute = (uint64_t)header->common.cab_descriptor_offset + next;
    uint8_t* p;

    if (visited >= limit || visited >= UNSHIELD_MAX_LIST_ENTRIES)
    {
      unshield_error("Too many %s list entries", what);
      return false;
    }

    p = unshield_header_check_buffer(header, absolute, OFFSET_LIST_SIZE);
    if (!p)
    {
      unshield_error("%s list entry at 0x%lx is out of bounds for header of %lu bytes",
          what, (unsigned long)absolute, (unsigned long)header->size);
      return false;
    }

    {
      uint32_t name_offset       = READ_UINT32(p);
      uint32_t descriptor_offset = READ_UINT32(p + 4);
      uint32_t following         = READ_UINT32(p + 8);

      (void)name_offset;

      if (!unshield_header_check(header,
            (uint64_t)header->common.cab_descriptor_offset + descriptor_offset, 1))
      {
        unshield_error("%s descriptor at 0x%lx is out of bounds for header of %lu bytes",
            what, (unsigned long)((uint64_t)header->common.cab_descriptor_offset + descriptor_offset),
            (unsigned long)header->size);
        return false;
      }

      if (!callback(header, descriptor_offset, userdata))
        return false;

      next = following;
    }

    visited++;
  }

  return true;
}

typedef struct
{
  void*** items;
  int count;
  int available;
  int limit;
} HeaderCollection;

static bool unshield_collection_append(HeaderCollection* collection, void* item)
{
  if (collection->count >= collection->limit)
    return false;

  if (collection->count == collection->available)
  {
    int new_available = collection->available ? collection->available << 1 : 16;
    void** resized;

    if (new_available > collection->limit)
      new_available = collection->limit;

    if (new_available <= collection->available)
      return false;

    resized = realloc(*collection->items, (size_t)new_available * sizeof(void*));
    if (!resized)
      return false;

    *collection->items = resized;
    collection->available = new_available;
  }

  (*collection->items)[collection->count++] = item;
  return true;
}

static bool unshield_component_list_entry(Header* header, uint32_t descriptor_offset, void* userdata)
{
  HeaderCollection* collection = userdata;
  UnshieldComponent* component = unshield_component_new(header, descriptor_offset);

  if (!component)
    return false;

  if (!unshield_collection_append(collection, component))
  {
    unshield_component_destroy(component);
    return false;
  }

  return true;
}

static bool unshield_file_group_list_entry(Header* header, uint32_t descriptor_offset, void* userdata)
{
  HeaderCollection* collection = userdata;
  UnshieldFileGroup* file_group = unshield_file_group_new(header, descriptor_offset);

  if (!file_group)
    return false;

  if (!unshield_collection_append(collection, file_group))
  {
    unshield_file_group_destroy(file_group);
    return false;
  }

  return true;
}

static bool unshield_header_get_components(Header* header)/*{{{*/
{
  HeaderCollection collection = { (void***)&header->components, 0, 0, UNSHIELD_MAX_COMPONENTS };
  int i;

  for (i = 0; i < MAX_COMPONENT_COUNT; i++)
  {
    if (header->cab.component_offsets[i])
    {
      if (!unshield_walk_offset_list(header, header->cab.component_offsets[i],
            unshield_component_list_entry, &collection,
            UNSHIELD_MAX_COMPONENTS, "component"))
        return false;
    }
  }

  header->component_count = collection.count;
  return true;
}  /*}}}*/

static bool unshield_header_get_file_groups(Header* header)/*{{{*/
{
  HeaderCollection collection = { (void***)&header->file_groups, 0, 0, UNSHIELD_MAX_FILE_GROUPS };
  int i;

  for (i = 0; i < MAX_FILE_GROUP_COUNT; i++)
  {
    if (header->cab.file_group_offsets[i])
    {
      if (!unshield_walk_offset_list(header, header->cab.file_group_offsets[i],
            unshield_file_group_list_entry, &collection,
            UNSHIELD_MAX_FILE_GROUPS, "file group"))
        return false;
    }
  }

  header->file_group_count = collection.count;
  return true;
}  /*}}}*/

static void unshield_free_string_buffers(Header* header);

/**
  Read all header files
 */
static bool unshield_read_headers(Unshield* unshield, int version)/*{{{*/
{
  int i;
  bool iterate = true;
  Header* previous = NULL;

  if (unshield->header_list)
  {
    unshield_warning("Already have a header list");
    return true;
  }

  for (i = 1; iterate; i++)
  {
    const char* suffix = HEADER_SUFFIX;
    FILE* file = unshield_fopen_for_reading(unshield, i, HEADER_SUFFIX);
    Header* header = NULL;

    if (file)
    {
      unshield_trace("Reading header from .hdr file %i.", i);
      iterate = false;
    }
    else
    {
      unshield_trace("Could not open .hdr file %i. Reading header from .cab file %i instead.",
          i, i);
      suffix = CABINET_SUFFIX;
      file = unshield_fopen_for_reading(unshield, i, CABINET_SUFFIX);
    }

    if (file)
    {
      size_t bytes_read;
      long long file_size;

      header = NEW1(Header);
      if (!header)
      {
        unshield_error("Failed to allocate header for file %i", i);
        FCLOSE(unshield, file);
        goto error;
      }

      header->index = i;

      file_size = FSIZE(unshield, file);
      if (file_size < 4 || (unsigned long long)file_size > (unsigned long long)SIZE_MAX)
      {
        unshield_error("Header file %i too small or too large", i);
        FCLOSE(unshield, file);
        goto error;
      }

      header->size = (size_t)file_size;

      if (unshield_uses_default_io(unshield) && !unshield->io_userdata)
      {
        /* Avoid keeping a private heap copy of the whole header: map it and
           let the operating system page it in. The already-open stream is
           left alone so the regular read path below still has a fallback if
           mapping is not possible on this filesystem. */
        char* path = unshield_resolve_input_path(unshield, i, suffix);

        if (path)
        {
          header->data = unshield_map_file(path, &header->size, &header->mapped);
          free(path);
        }
      }

      if (!header->data)
      {
        header->data = malloc(header->size);
        if (!header->data)
        {
          unshield_error("Failed to allocate memory for header file %i", i);
          FCLOSE(unshield, file);
          goto error;
        }

        if (file)
        {
          bytes_read = unshield_fread(unshield, header->data, 1, header->size, file);

          if (bytes_read != header->size)
          {
            unshield_error("Failed to read from header file %i. Expected = %lu, read = %lu",
                i, (unsigned long)header->size, (unsigned long)bytes_read);
            FCLOSE(unshield, file);
            goto error;
          }
        }
        else
        {
          unshield_error("Failed to read header file %i", i);
          goto error;
        }
      }

      FCLOSE(unshield, file);

      if (!unshield_get_common_header(header))
      {
        unshield_error("Failed to read common header from header file %i", i);
        goto error;
      }

      if (version != -1)
      {
        header->major_version = version;
      }
      else if (header->common.version >> 24 == 1)
      {
        header->major_version = (header->common.version >> 12) & 0xf;
      }
      else if (header->common.version >> 24 == 2
               || header->common.version >> 24 == 4)
      {
        header->major_version = (header->common.version & 0xffff);
        if (header->major_version != 0)
          header->major_version = header->major_version / 100;
      }

#if 0
      if (header->major_version < 5)
        header->major_version = 5;
#endif

      unshield_trace("Version 0x%08x handled as major version %i", 
          header->common.version,
          header->major_version);

      if (!unshield_get_cab_descriptor(header))
      {
        unshield_error("Failed to read CAB descriptor from header file %i", i);
        goto error;
      }

      if (!unshield_get_file_table(header))
      {
        unshield_error("Failed to read file table from header file %i", i);
        goto error;
      }

      if (!unshield_header_get_components(header))
      {
        unshield_error("Failed to read components from header file %i", i);
        goto error;
      }

      if (!unshield_header_get_file_groups(header))
      {
        unshield_error("Failed to read file groups from header file %i", i);
        goto error;
      }

      if (previous)
        previous->next = header;
      else
        previous = unshield->header_list = header;

      continue;

error:
      if (header)
      {
        int j;

        if (header->components)
        {
          for (j = 0; j < header->component_count; j++)
            unshield_component_destroy(header->components[j]);
          free(header->components);
        }

        if (header->file_groups)
        {
          for (j = 0; j < header->file_group_count; j++)
            unshield_file_group_destroy(header->file_groups[j]);
          free(header->file_groups);
        }

        unshield_free_string_buffers(header);
        FREE(header->file_table);
        if (header->mapped)
          unshield_unmap_file(header->data, header->size);
        else
          FREE(header->data);
        FREE(header);
      }
      iterate = false;
    }
    else
      iterate = false;
  }

  return (unshield->header_list != NULL);
}/*}}}*/

Unshield* unshield_open(const char* filename)/*{{{*/
{
  return unshield_open_force_version(filename, -1);
}/*}}}*/

Unshield* unshield_open_force_version(const char* filename, int version)/*{{{*/
{
  return unshield_open2_force_version(filename, version, NULL, NULL);
}/*}}}*/

Unshield* unshield_open2(const char* filename, const UnshieldIoCallbacks* callbacks, void* userdata)/*{{{*/
{
  return unshield_open2_force_version(filename, -1, callbacks, userdata);
}/*}}}*/

Unshield* unshield_open2_force_version(const char* filename, int version, const UnshieldIoCallbacks* callbacks, void* userdata)/*{{{*/
{
  Unshield* unshield = NEW1(Unshield);
  if (!unshield)
  {
    unshield_error("Failed to allocate memory for Unshield structure");
    goto error;
  }

  unshield->io_callbacks = callbacks == NULL ? &unshield_default_io_callbacks : callbacks;
  unshield->io_userdata = userdata;
  unshield->default_io_callbacks = (callbacks == NULL);

  if (!unshield_create_filename_pattern(unshield, filename))
  {
    unshield_error("Failed to create filename pattern");
    goto error;
  }

  if (!unshield_read_headers(unshield, version))
  {
    unshield_error("Failed to read header files");
    goto error;
  }

  return unshield;

error:
  unshield_close(unshield);
  return NULL;
}/*}}}*/


static void unshield_free_string_buffers(Header* header)
{
  StringBuffer* current = header->string_buffer;
  header->string_buffer = NULL;

  while (current != NULL)
  {
    StringBuffer* next = current->next;
    FREE(current->string);
    FREE(current);
    current = next;
  }
}

void unshield_close(Unshield* unshield)/*{{{*/
{
  if (unshield)
  {
    Header* header;

    for(header = unshield->header_list; header; )
    {
      Header* next = header->next;
      int i;

      unshield_free_string_buffers(header);

			if (header->components)
			{
				for (i = 0; i < header->component_count; i++)
					unshield_component_destroy(header->components[i]);
				free(header->components);
			}

			if (header->file_groups)
			{
				for (i = 0; i < header->file_group_count; i++)
					unshield_file_group_destroy(header->file_groups[i]);
				free(header->file_groups);
			}

      if (header->file_descriptors)
      {
        for (i = 0; i < (int)header->cab.file_count; i++)
          FREE(header->file_descriptors[i]);
        free(header->file_descriptors);
      }

      FREE(header->file_table);

      if (header->mapped)
        unshield_unmap_file(header->data, header->size);
      else
        FREE(header->data);
      FREE(header);

      header = next;
    }

    FREE(unshield->filename_pattern);
    free(unshield);
  }
}/*}}}*/

bool unshield_is_unicode(Unshield* unshield)
{
  if (unshield && unshield->header_list)
  {
    Header* header = unshield->header_list;

    return header->major_version >= 17;
  }
  else
    return false;
}
