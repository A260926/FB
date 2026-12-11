#include "internal.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>

int unshield_component_count(Unshield* unshield)
{
  Header* header = unshield ? unshield->header_list : NULL;
  return header ? header->component_count : -1;
}

const char* unshield_component_name(Unshield* unshield, int index)
{
  Header* header = unshield ? unshield->header_list : NULL;

  if (header && index >= 0 && index < header->component_count)
    return header->components[index]->name;
  else
    return NULL;
}

UnshieldComponent* unshield_component_new(Header* header, uint32_t offset)
{
  UnshieldComponent* self = NEW1(UnshieldComponent);
  uint8_t* p;
  uint8_t* table;
  uint32_t file_group_table_offset;
  uint64_t files_offset;
  unsigned i;
  size_t descriptor_size;

  if (!self)
    return NULL;

  /* name_offset (+ rest of the descriptor) */
  if (header->major_version == 0 || header->major_version == 5)
    descriptor_size = 4 + 0x6c + 2 + 4;
  else
    descriptor_size = 4 + 0x6b + 2 + 4;

  p = unshield_header_check_buffer(header,
      (uint64_t)header->common.cab_descriptor_offset + offset, descriptor_size);
  if (!p)
  {
    unshield_error("Component descriptor at 0x%lx is out of bounds for header of %lu bytes",
        (unsigned long)((uint64_t)header->common.cab_descriptor_offset + offset),
        (unsigned long)header->size);
    free(self);
    return NULL;
  }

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

  switch (header->major_version)
  {
    case 0:
    case 5:
      p += 0x6c;
      break;

    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
    default:
      p += 0x6b;
      break;
  }

  self->file_group_count = READ_UINT16(p); p += 2;
  if (self->file_group_count > MAX_FILE_GROUP_COUNT)
  {
    unshield_error("Component has too many file groups (%u)",
        self->file_group_count);
    free(self);
    return NULL;
  }

  self->file_group_names = NEW(const char*, self->file_group_count);
  if (self->file_group_count && !self->file_group_names)
  {
    free(self);
    return NULL;
  }

  file_group_table_offset = READ_UINT32(p); p += 4;

  files_offset = (uint64_t)header->common.cab_descriptor_offset + file_group_table_offset;

  table = unshield_header_check_buffer(header, files_offset,
      (uint64_t)self->file_group_count * 4);
  if (self->file_group_count && !table)
  {
    unshield_error("Component file group table at 0x%lx is out of bounds",
        (unsigned long)files_offset);
    FREE(self->file_group_names);
    free(self);
    return NULL;
  }

  for (i = 0; i < self->file_group_count; i++)
  {
    const char* name = unshield_header_get_string(header, READ_UINT32(table));
    if (!name)
    {
      FREE(self->file_group_names);
      free(self);
      return NULL;
    }
    self->file_group_names[i] = name;
    table += 4;
  }

  return self;
}

void unshield_component_destroy(UnshieldComponent* self)
{
  if (self)
  {
    FREE(self->file_group_names);
    free(self);
  }
}
