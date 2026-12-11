/*
 * Unsquash a squashfs filesystem.  This is a highly compressed read only
 * filesystem.
 *
 * Copyright (c) 2019, 2021, 2022, 2023, 2025
 * Phillip Lougher <phillip@squashfs.org.uk>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2,
 * or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * unsquash-34.c
 *
 * Helper functions used by unsquash-3 and unsquash-4.
 */

#include "unsquashfs.h"
#include "alloc.h"

static unsigned int **inumber_table = NULL;

void insert_lookup(unsigned int number, char *pathname);

long long *alloc_index_table(int indexes)
{
	static long long *alloc_table = NULL;
	static int alloc_size = 0;
	int length = indexes * sizeof(long long);

	if(alloc_size < length || length == 0) {
		if(length == 0) {
			free(alloc_table);
			alloc_table = NULL;
		} else
			alloc_table = REALLOC(alloc_table, length);
		alloc_size = length;
	}

	return alloc_table;
}


/* These functions implement a bit-table to track whether directories have been
 * already visited.  This is to trap corrupted filesystems which have multiple
 * links to the same directory, which is invalid, and which may also create
 * a directory loop, where Unsquashfs will endlessly recurse until either
 * the pathname is too large (extracting), or the stack overflows.
 *
 * Each index entry is 8 Kbytes, and tracks 65536 inode numbers.  The index is
 * allocated on demand because Unsquashfs may not walk the complete filesystem.
 */
static void create_inumber_table()
{
	int indexes = INUMBER_INDEXES(sBlk.s.inodes);

	inumber_table = MALLOC(indexes * sizeof(unsigned int *));
	memset(inumber_table, 0, indexes * sizeof(unsigned int *));
}


int inumber_lookup(unsigned int number)
{
	int index = INUMBER_INDEX(number - 1);
	int offset = INUMBER_OFFSET(number - 1);
	unsigned int bit = INUMBER_BIT(number - 1);

	if(inumber_table == NULL)
		create_inumber_table();

	/* Lookup number in the bit table */
	if(inumber_table[index] && (inumber_table[index][offset] & bit))
		return TRUE;

	if(inumber_table[index] == NULL) {
		inumber_table[index] = MALLOC(INUMBER_BYTES);
		memset(inumber_table[index], 0, INUMBER_BYTES);
	}

	inumber_table[index][offset] |= bit;
	return FALSE;
}


void free_inumber_table()
{
	int i, indexes = INUMBER_INDEXES(sBlk.s.inodes);

	if(inumber_table) {
		for(i = 0; i < indexes; i++)
			if(inumber_table[i])
				free(inumber_table[i]);
		free(inumber_table);
		inumber_table = NULL;
	}
}


/* These functions implement a lookup table to track creation of (non-directory)
 * inodes, and to discover if a hard-link to a previously created file should
 * be made.
 *
 * Two distinct, compact structures are used instead of a dense pointer array
 * holding a strdup()'d pathname for every inode:
 *
 *  - seen_table: a bit table (one bit per inode number, allocated in on-demand
 *    chunks) used only to de-duplicate inodes while counting blocks during the
 *    pre-scans.
 *
 *  - hardlink_table: an open addressing hash map which stores the on-disk
 *    pathname of the first occurrence of each inode that actually has more
 *    than one link (nlink > 1).  Single-link inodes can never be the target
 *    of a hard link, so storing them would only waste memory.  The table grows
 *    on demand and stays small because real filesystems only hard-link a small
 *    fraction of their inodes.
 */

#define SEEN_INDEX(NUMBER)	((NUMBER) >> 16)
#define SEEN_OFFSET(NUMBER)	(((NUMBER) & 0xffff) >> 5)
#define SEEN_BIT(NUMBER)	(1u << ((NUMBER) & 0x1f))
#define SEEN_BYTES		8192

static unsigned int **seen_table = NULL;

struct hardlink_entry {
	unsigned int	inode_number;
	char		*pathname;
};

static struct hardlink_entry *hardlink_table = NULL;
static unsigned int hardlink_capacity, hardlink_count;
#define HARDLINK_INITIAL_CAPACITY	64

static void create_seen_table()
{
	int indexes = INUMBER_INDEXES(sBlk.s.inodes);

	seen_table = MALLOC(indexes * sizeof(unsigned int *));
	memset(seen_table, 0, indexes * sizeof(unsigned int *));
}


/* Mark an inode as encountered.  Returns TRUE if it had already been seen. */
int inode_seen(unsigned int number)
{
	int index = SEEN_INDEX(number - 1);
	int offset = SEEN_OFFSET(number - 1);
	unsigned int bit = SEEN_BIT(number - 1);

	if(seen_table == NULL)
		create_seen_table();

	if(seen_table[index] && (seen_table[index][offset] & bit))
		return TRUE;

	if(seen_table[index] == NULL) {
		seen_table[index] = MALLOC(SEEN_BYTES);
		memset(seen_table[index], 0, SEEN_BYTES);
	}

	seen_table[index][offset] |= bit;
	return FALSE;
}


static void free_seen_table()
{
	int i, indexes = INUMBER_INDEXES(sBlk.s.inodes);

	if(seen_table) {
		for(i = 0; i < indexes; i++)
			free(seen_table[i]);
		free(seen_table);
		seen_table = NULL;
	}
}


static unsigned int hardlink_hash(unsigned int number)
{
	/* 64-bit mix (splitmix64 finaliser) to spread inode numbers well. */
	unsigned long long x = (unsigned long long) number +
		0x9e3779b97f4a7c15ULL;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
	return (unsigned int)(x ^ (x >> 31));
}


static void hardlink_grow(void)
{
	unsigned int old_capacity = hardlink_capacity;
	struct hardlink_entry *old_table = hardlink_table;
	unsigned int i, new_capacity = old_capacity ? old_capacity * 2 :
		HARDLINK_INITIAL_CAPACITY;

	hardlink_table = MALLOC(new_capacity * sizeof(struct hardlink_entry));
	memset(hardlink_table, 0, new_capacity * sizeof(struct hardlink_entry));
	hardlink_capacity = new_capacity;
	hardlink_count = 0;

	for(i = 0; i < old_capacity; i++)
		if(old_table[i].pathname != NULL)
			insert_lookup(old_table[i].inode_number,
				old_table[i].pathname);

	free(old_table);
}


char *lookup(unsigned int number)
{
	unsigned int i, hash;

	if(hardlink_table == NULL)
		return NULL;

	hash = hardlink_hash(number);
	for(i = hash & (hardlink_capacity - 1);
			hardlink_table[i].pathname != NULL;
			i = (i + 1) & (hardlink_capacity - 1))
		if(hardlink_table[i].inode_number == number)
			return hardlink_table[i].pathname;

	return NULL;
}


void insert_lookup(unsigned int number, char *pathname)
{
	unsigned int i, hash;

	if(hardlink_table == NULL ||
			hardlink_count + 1 >= hardlink_capacity * 3 / 4)
		hardlink_grow();

	hash = hardlink_hash(number);
	for(i = hash & (hardlink_capacity - 1);
			hardlink_table[i].pathname != NULL;
			i = (i + 1) & (hardlink_capacity - 1))
		if(hardlink_table[i].inode_number == number) {
			/* duplicate insert: keep the first pathname */
			free(pathname);
			return;
		}

	hardlink_table[i].inode_number = number;
	hardlink_table[i].pathname = pathname;
	hardlink_count ++;
}


void free_lookup_table(int free_pathname)
{
	unsigned int i;

	free_seen_table();

	if(hardlink_table) {
		if(free_pathname)
			for(i = 0; i < hardlink_capacity; i++)
				free(hardlink_table[i].pathname);
		free(hardlink_table);
		hardlink_table = NULL;
	}

	hardlink_capacity = hardlink_count = 0;
}
