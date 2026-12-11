#include "internal.h"
#include "log.h"
#include <limits.h>

int unshield_directory_count(Unshield* unshield)
{
  if (unshield && unshield->header_list)
  {
    /* XXX: multi-volume support... */
    Header* header = unshield->header_list;

    if (header->cab.directory_count > INT_MAX)
      return INT_MAX;

    return (int)header->cab.directory_count;
  }
  else
    return -1;
}

const char* unshield_directory_name(Unshield* unshield, int index)
{
  if (unshield && unshield->header_list && index >= 0)
  {
    /* XXX: multi-volume support... */
    Header* header = unshield->header_list;

    if (index < (int)header->cab.directory_count &&
        (uint64_t)index < header->file_table_count)
    {
      uint64_t offset = (uint64_t)header->common.cab_descriptor_offset +
                        (uint64_t)header->cab.file_table_offset +
                        (uint64_t)header->file_table[index];

      return unshield_header_get_string_at(header, offset);
    }
  }

  unshield_warning("Failed to get directory name %i", index);
  return NULL;
}
