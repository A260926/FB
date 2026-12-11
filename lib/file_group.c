#include "internal.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>

#define VERBOSE 1

UnshieldFileGroup* unshield_file_group_new(Header* header, uint32_t offset)/*{{{*/
{
  UnshieldFileGroup* self = NEW1(UnshieldFileGroup);
  uint8_t* p;
  size_t descriptor_size;

  if (!self)
    return NULL;

  if (header->major_version <= 5)
    descriptor_size = 4 + 0x48 + 8;
  else
    descriptor_size = 4 + 0x12 + 8;

  p = unshield_header_check_buffer(header,
      (uint64_t)header->common.cab_descriptor_offset + offset, descriptor_size);
  if (!p)
  {
    unshield_error("File group descriptor at 0x%lx is out of bounds for header of %lu bytes",
        (unsigned long)((uint64_t)header->common.cab_descriptor_offset + offset),
        (unsigned long)header->size);
    free(self);
    return NULL;
  }

#if VERBOSE
  unshield_trace("File group descriptor offset: %08x", offset);
#endif

  {
    uint32_t name_offset = READ_UINT32(p);

    self->name = name_offset ? unshield_header_get_string(header, name_offset) : "";
    if (!self->name)
    {
      free(self);
      return NULL;
    }
  }
  p += 4;

  if (header->major_version <= 5)
    p += 0x48;
  else
    p += 0x12;

  self->first_file = READ_INT32(p); p += 4;
  self->last_file  = READ_INT32(p); p += 4;

#if VERBOSE
  unshield_trace("File group %08x first file = %i, last file = %i",
      offset, self->first_file, self->last_file);
#endif

  return self;
}/*}}}*/

void unshield_file_group_destroy(UnshieldFileGroup* self)/*{{{*/
{
  FREE(self);
}/*}}}*/

int unshield_file_group_count(Unshield* unshield)/*{{{*/
{
  Header* header = unshield ? unshield->header_list : NULL;
  return header ? header->file_group_count : -1;
}/*}}}*/

UnshieldFileGroup* unshield_file_group_get(Unshield* unshield, int index)
{
  Header* header = unshield ? unshield->header_list : NULL;

  if (header && index >= 0 && index < header->file_group_count)
    return header->file_groups[index];
  else
    return NULL;
}

UnshieldFileGroup* unshield_file_group_find(Unshield* unshield, const char* name)
{
  Header* header = unshield ? unshield->header_list : NULL;
  int i;

  if (!header || !name)
    return NULL;

  for (i = 0; i < header->file_group_count; i++)
  {
    if (header->file_groups[i]->name && STREQ(header->file_groups[i]->name, name))
      return header->file_groups[i];
  }

  return NULL;
}

const char* unshield_file_group_name(Unshield* unshield, int index)/*{{{*/
{
  Header* header = unshield ? unshield->header_list : NULL;

  if (header && index >= 0 && index < header->file_group_count)
    return header->file_groups[index]->name;
  else
    return NULL;
}/*}}}*/
