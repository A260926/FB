/*
 * Unsquash a squashfs filesystem.  This is a highly compressed read only
 * filesystem.
 *
 * Copyright (c) 2009, 2010, 2011, 2012, 2013, 2019, 2021, 2022, 2023, 2024,
 * 2025, 2026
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
 * unsquash-4.c
 */

#include "unsquashfs.h"
#include "squashfs_swap.h"
#include "xattr.h"
#include "compressor.h"
#include "alloc.h"
#include "maths.h"

static unsigned int *id_table;
static squashfs_operations ops;
static long long block_start;
static unsigned int block_offset;

/*
 * Fragment table access is demand-driven and bounded: only the index of
 * fragment-table metadata blocks is kept (one u64 pointer per 8 Kbyte
 * of fragment entries), and the fragment entry blocks are decompressed
 * into a small LRU cache.  The old code materialised the whole
 * fragments*16 byte table up front, which allowed a corrupted super
 * block with a huge fragment count to allocate tens of MiB before the
 * read failed.
 */
static long long *fragment_index;
static int fragment_indexes;

#ifndef FRAGMENT_CACHE_SLOTS
#define FRAGMENT_CACHE_SLOTS	4
#endif

struct fragment_block {
	long long	start;
	int		length;
	unsigned int	used;
	char		data[SQUASHFS_METADATA_SIZE] __attribute__((aligned(16)));
};

static struct fragment_block frag_block_cache[FRAGMENT_CACHE_SLOTS];
static unsigned int frag_block_cache_tick;

static struct fragment_block *fragment_block_get(int index)
{
	long long start = fragment_index[index];
	struct fragment_block *b, *victim = &frag_block_cache[0];
	int i;

	for(i = 0; i < FRAGMENT_CACHE_SLOTS; i++) {
		b = &frag_block_cache[i];

		if(b->length > 0 && b->start == start) {
			b->used = ++frag_block_cache_tick;
			return b;
		}

		if(victim->length == 0 || b->used < victim->used)
			victim = b;
	}

	b = victim;
	b->start = start;
	b->length = 0;
	{
		long long table_bytes = squashfs_fragment_bytes(sBlk.s.fragments);
		int expected = (index + 1) != fragment_indexes ?
					SQUASHFS_METADATA_SIZE :
					(int) (table_bytes &
						(SQUASHFS_METADATA_SIZE - 1));
		int res = read_block(fd, start, NULL, expected, b->data);

		if(res == FALSE)
			return NULL;

		b->length = res;
	}
	b->used = ++frag_block_cache_tick;

	return b;
}

static void init_block_list(long long start, unsigned int offset)
{
	block_start = start;
	block_offset = offset;
}


static int next_block_list()
{
	int res;
	unsigned int block_size;

	res = read_inode_data(&block_size, &block_start, &block_offset, sizeof(unsigned int));
	if(res == FALSE)
		EXIT_UNSQUASH("next_block_list: failed to read "
			"inode index %lld:%d\n", block_start, block_offset);

	return (int) SQUASHFS_INSWAP_INT(block_size);
}


static int read_fragment_table(long long *table_start)
{
	/*
	 * Note on overflow limits:
	 * Size of SBlk.s.fragments is 2^32 (unsigned int)
	 * Max size of bytes is 2^32*16 or 2^36
	 * Max indexes is (2^32*16)/8K or 2^23
	 * Max length is ((2^32*16)/8K)*8 or 2^26 or 64M
	 */
	int res;
	unsigned int i;
	long long bytes;
	int indexes, length;

	bytes = squashfs_fragment_bytes(sBlk.s.fragments);
	indexes = squashfs_fragment_indexes(sBlk.s.fragments);
	length = squashfs_fragment_index_bytes(sBlk.s.fragments);

	if(indexes <= 0 || length <= 0 || bytes <= 0) {
		ERROR("read_fragment_table: Bad fragment count in super block\n");
		return FALSE;
	}

	/*
	 * The size of the index table (length bytes) should match the
	 * table start and end points
	 */
	if((long long) length != (*table_start - sBlk.s.fragment_table_start)) {
		ERROR("read_fragment_table: Bad fragment count in super block\n");
		return FALSE;
	}

	/* The index table must lie inside the filesystem image */
	if(sBlk.s.fragment_table_start < 0 ||
			sBlk.s.fragment_table_start + length > sBlk.s.bytes_used) {
		ERROR("read_fragment_table: fragment table index out of range\n");
		return FALSE;
	}

	TRACE("read_fragment_table: %u fragments, reading %d fragment indexes "
		"from 0x%llx\n", sBlk.s.fragments, indexes,
		sBlk.s.fragment_table_start);

	fragment_index = MALLOC((size_t) indexes * sizeof(long long));
	res = read_fs_data(fd, sBlk.s.fragment_table_start, length,
								fragment_index);
	if(res == FALSE) {
		ERROR("read_fragment_table: failed to read fragment table "
			"index\n");
		return FALSE;
	}
	SQUASHFS_INSWAP_FRAGMENT_INDEXES(fragment_index, indexes);
	fragment_indexes = indexes;

	/*
	 * Validate every fragment-table metadata block by decompressing it
	 * through the bounded cache.  This keeps the old eager check that
	 * a corrupted or garbage index fails here, without materialising
	 * the whole fragment entry table.
	 */
	for(i = 0; i < (unsigned int) indexes; i++) {
		if(fragment_block_get((int) i) == NULL) {
			ERROR("read_fragment_table: failed to read fragment "
				"table index\n");
			return FALSE;
		}
	}

	*table_start = fragment_index[0];
	return TRUE;
}


static void read_fragment(unsigned int fragment, long long *start_block, int *size)
{
	long long offset;
	int block_index;
	unsigned int block_offset;
	struct fragment_block *b;
	struct squashfs_fragment_entry fragment_entry;

	TRACE("read_fragment: reading fragment %d\n", fragment);

	if(fragment >= sBlk.s.fragments)
		EXIT_UNSQUASH("File system corrupted - fragment index in inode too large (fragment: %u)\n", fragment);

	offset = (long long) fragment * sizeof(struct squashfs_fragment_entry);
	block_index = (int) (offset / SQUASHFS_METADATA_SIZE);
	block_offset = (unsigned int) (offset % SQUASHFS_METADATA_SIZE);

	if(block_index >= fragment_indexes)
		EXIT_UNSQUASH("File system corrupted - fragment table index out of range\n");

	b = fragment_block_get(block_index);
	if(b == NULL)
		EXIT_UNSQUASH("File system corrupted - failed to read fragment table\n");

	if(block_offset + sizeof(fragment_entry) > (unsigned int) b->length)
		EXIT_UNSQUASH("File system corrupted - fragment entry beyond table block\n");

	memcpy(&fragment_entry, b->data + block_offset, sizeof(fragment_entry));
	SQUASHFS_INSWAP_FRAGMENT_ENTRY(&fragment_entry);

	*start_block = fragment_entry.start_block;
	*size = fragment_entry.size;
}


static struct inode *read_inode(unsigned int start_block, unsigned int offset)
{
	static union squashfs_inode_header header;
	long long start = ADD_OVERFLOW(sBlk.s.inode_table_start, start_block);
	long long st = start;
	unsigned int off = offset;
	static struct inode i;
	int res;

	TRACE("read_inode: reading inode [%d:%d]\n", start_block,  offset);

	res = read_inode_data(&header.base, &st, &off, sizeof(header.base));
	if(res == FALSE)
		EXIT_UNSQUASH("read_inode: failed to read inode %lld:%d\n", st, off);

	SQUASHFS_INSWAP_BASE_INODE_HEADER(&header.base);

	if(header.base.uid >= sBlk.s.no_ids)
		EXIT_UNSQUASH("File system corrupted - uid index in inode too large (uid: %u)\n", header.base.uid);

	if(header.base.guid >= sBlk.s.no_ids)
		EXIT_UNSQUASH("File system corrupted - gid index in inode too large (gid: %u)\n", header.base.guid);

	if(header.base.inode_type < 1 || header.base.inode_type > 14)
		EXIT_UNSQUASH("File system corrupted - invalid type in inode (type: %u)\n", header.base.inode_type);

	if(header.base.inode_number > sBlk.s.inodes)
		EXIT_UNSQUASH("File system corrupted - inode number in inode too large (inode_number: %u)\n", header.base.inode_number);

	if(header.base.inode_number == 0)
		EXIT_UNSQUASH("File system corrupted - inode number zero is invalid\n");

	i.uid = (uid_t) id_table[header.base.uid];
	i.gid = (uid_t) id_table[header.base.guid];
	i.mode = lookup_type[header.base.inode_type] | header.base.mode;
	i.type = header.base.inode_type;
	if(time_opt)
		i.time = timeval;
	else
		i.time = header.base.mtime;
	i.inode_number = header.base.inode_number;

	switch(header.base.inode_type) {
		case SQUASHFS_DIR_TYPE: {
			struct squashfs_dir_inode_header *inode = &header.dir;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_DIR_INODE_HEADER(inode);

			i.data = inode->file_size;
			i.offset = inode->offset;
			i.start = inode->start_block;
			i.xattr = SQUASHFS_INVALID_XATTR;
			break;
		}
		case SQUASHFS_LDIR_TYPE: {
			struct squashfs_ldir_inode_header *inode = &header.ldir;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_LDIR_INODE_HEADER(inode);

			i.data = inode->file_size;
			i.offset = inode->offset;
			i.start = inode->start_block;
			i.xattr = inode->xattr;
			break;
		}
		case SQUASHFS_FILE_TYPE: {
			struct squashfs_reg_inode_header *inode = &header.reg;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_REG_INODE_HEADER(inode);

			i.frag_bytes = squashfs_file_frag(inode->file_size,
				inode->fragment, &sBlk.s);
			i.blocks = squashfs_file_blocks(inode->file_size,
				inode->fragment, &sBlk.s);
			i.data = inode->file_size;
			i.fragment = inode->fragment;
			i.offset = inode->offset;
			i.start = inode->start_block;
			i.block_start = start;
			i.block_offset = offset;
			i.sparse = 0;
			i.xattr = SQUASHFS_INVALID_XATTR;
			break;
		}	
		case SQUASHFS_LREG_TYPE: {
			struct squashfs_lreg_inode_header *inode = &header.lreg;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_LREG_INODE_HEADER(inode);

			if(inode->file_size < 0)
				EXIT_UNSQUASH("File system corrupted - negative file size in inode\n");

			i.frag_bytes = squashfs_file_frag(inode->file_size,
				inode->fragment, &sBlk.s);
			i.blocks = squashfs_file_blocks(inode->file_size,
				inode->fragment, &sBlk.s);
			i.data = inode->file_size;
			i.fragment = inode->fragment;
			i.offset = inode->offset;
			i.start = inode->start_block;
			i.block_start = start;
			i.block_offset = offset;
			i.sparse = inode->sparse != 0;
			i.xattr = inode->xattr;
			break;
		}	
		case SQUASHFS_SYMLINK_TYPE:
		case SQUASHFS_LSYMLINK_TYPE: {
			struct squashfs_symlink_inode_header *inode = &header.symlink;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_SYMLINK_INODE_HEADER(inode);

			if(inode->symlink_size > SQUASHFS_SYMLINK_MAX)
				EXIT_UNSQUASH("File system corrupted - symlink_size in inode too large (symlink_size: %u)\n", inode->symlink_size);

			i.symlink = MALLOC(inode->symlink_size + 1);
			res = read_inode_data(i.symlink, &start, &offset, inode->symlink_size);
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode symbolic link %lld:%d\n", start, offset);

			i.symlink[inode->symlink_size] = '\0';
			i.data = inode->symlink_size;

			if(header.base.inode_type == SQUASHFS_LSYMLINK_TYPE) {
				res = read_inode_data(&i.xattr, &start, &offset, sizeof(unsigned int));
				SQUASHFS_INSWAP_INTS(&i.xattr, 1);
			} else
				i.xattr = SQUASHFS_INVALID_XATTR;
			break;
		}
 		case SQUASHFS_BLKDEV_TYPE:
	 	case SQUASHFS_CHRDEV_TYPE: {
			struct squashfs_dev_inode_header *inode = &header.dev;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_DEV_INODE_HEADER(inode);

			i.data = inode->rdev;
			i.xattr = SQUASHFS_INVALID_XATTR;
			break;
		}
 		case SQUASHFS_LBLKDEV_TYPE:
	 	case SQUASHFS_LCHRDEV_TYPE: {
			struct squashfs_ldev_inode_header *inode = &header.ldev;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_LDEV_INODE_HEADER(inode);

			i.data = inode->rdev;
			i.xattr = inode->xattr;
			break;
		}
		case SQUASHFS_FIFO_TYPE:
		case SQUASHFS_SOCKET_TYPE:
			i.data = 0;
			i.xattr = SQUASHFS_INVALID_XATTR;
			break;
		case SQUASHFS_LFIFO_TYPE:
		case SQUASHFS_LSOCKET_TYPE: {
			struct squashfs_lipc_inode_header *inode = &header.lipc;

			res = read_inode_data(inode, &start, &offset, sizeof(*inode));
			if(res == FALSE)
				EXIT_UNSQUASH("read_inode: failed to read "
					"inode %lld:%d\n", start, offset);

			SQUASHFS_INSWAP_LIPC_INODE_HEADER(inode);

			i.data = 0;
			i.xattr = inode->xattr;
			break;
		}
		default:
			EXIT_UNSQUASH("Unknown inode type %d in read_inode!\n",
				header.base.inode_type);
	}
	return &i;
}


static struct dir *squashfs_opendir(unsigned int block_start, unsigned int offset,
		struct inode **i)
{
	struct dir *dir;

	TRACE("squashfs_opendir: inode start block %d, offset %d\n",
		block_start, offset);

	*i = read_inode(block_start, offset);

	dir = MALLOC(sizeof(struct dir));
	dir->dir_count = 0;
	dir->mode = (*i)->mode;
	dir->uid = (*i)->uid;
	dir->guid = (*i)->gid;
	dir->mtime = (unsigned int) (*i)->time;
	dir->xattr = (*i)->xattr;
	dir->dirs = NULL;
	dir->cur_entry = NULL;

	/* Streaming directory iterator state (see squashfs_readdir_stream) */
	dir->streaming = TRUE;
	dir->corrupt = FALSE;
	dir->header_entries = 0;
	dir->prev_valid = FALSE;
	dir->ent_start_block = 0;
	dir->namebuf[0] = '\0';
	dir->prev_name[0] = '\0';

	if((*i)->data == 3) {
		/* Empty directory: the listing is zero bytes (file_size = 3) */
		dir->bytes_left = 0;
		dir->stream_blk = 0;
		dir->stream_off = 0;
		return dir;
	}

	/*
	 * The concise ("-llc") listing only needs to know whether the
	 * directory is empty before its entries are iterated.
	 */
	dir->dir_count = 1;
	dir->stream_blk = ADD_OVERFLOW(sBlk.s.directory_table_start,
					(*i)->start);
	dir->stream_off = (unsigned int) (*i)->offset;
	dir->bytes_left = SUB_POS((*i)->data, 3);

	return dir;
}


static int read_id_table(long long *table_start)
{
	/*
	 * Note on overflow limits:
	 * Size of SBlk.s.no_ids is 2^16 (unsigned short)
	 * Max size of bytes is 2^16*4 or 256K
	 * Max indexes is (2^16*4)/8K or 32
	 * Max length is ((2^16*4)/8K)*8 or 256
	 */
	int res, i;
	int bytes = squashfs_id_bytes(sBlk.s.no_ids);
	int indexes = squashfs_id_blocks(sBlk.s.no_ids);
	int length = squashfs_id_block_bytes(sBlk.s.no_ids);
	long long *id_index_table;

	/*
	 * The size of the index table (length bytes) should match the
	 * table start and end points
	 */
	if(length != (*table_start - sBlk.s.id_table_start)) {
		ERROR("read_id_table: Bad id count in super block\n");
		return FALSE;
	}

	TRACE("read_id_table: no_ids %d\n", sBlk.s.no_ids);

	id_index_table = alloc_index_table(indexes);
	id_table = MALLOC(bytes);
	res = read_fs_data(fd, sBlk.s.id_table_start, length, id_index_table);
	if(res == FALSE) {
		ERROR("read_id_table: failed to read id index table\n");
		return FALSE;
	}
	SQUASHFS_INSWAP_ID_BLOCKS(id_index_table, indexes);

	/*
	 * id_index_table[0] stores the start of the compressed id blocks.
	 * This by definition is also the end of the previous filesystem
	 * table - this may be the exports table if it is present, or the
	 * fragments table if it isn't.
	 */
	*table_start = id_index_table[0];

	for(i = 0; i < indexes; i++) {
		int expected = (i + 1) != indexes ? SQUASHFS_METADATA_SIZE :
					bytes & (SQUASHFS_METADATA_SIZE - 1);
		res = read_block(fd, id_index_table[i], NULL, expected,
			((char *) id_table) + i * SQUASHFS_METADATA_SIZE);
		if(res == FALSE) {
			ERROR("read_id_table: failed to read id table block"
				"\n");
			return FALSE;
		}
	}

	SQUASHFS_INSWAP_INTS(id_table, sBlk.s.no_ids);

	return TRUE;
}


static int parse_exports_table(long long *table_start)
{
	/*
	 * Note on overflow limits:
	 * Size of SBlk.s.inodes is 2^32 (unsigned int)
	 * Max indexes is (2^32*8)/8K or 2^22
	 * Max length is ((2^32*8)/8K)*8 or 2^25
	 *
	 * Unsquashfs never uses the export table contents; it only needs
	 * export_index_table[0], which gives the start of the export blocks
	 * and hence the end of the previous (fragment) table for the layout
	 * checks.  Read just that first pointer instead of allocating and
	 * reading the whole index.
	 */
	int length = squashfs_lookup_block_bytes(sBlk.s.inodes);
	long long first;

	if(sBlk.s.inodes == 0 || length <= 0) {
		ERROR("parse_exports_table: Bad inode count in super block\n");
		return FALSE;
	}

	/*
	 * The size of the index table (length bytes) should match the
	 * table start and end points
	 */
	if((long long) length != (*table_start - sBlk.s.lookup_table_start)) {
		ERROR("parse_exports_table: Bad inode count in super block\n");
		return FALSE;
	}

	if(sBlk.s.lookup_table_start < 0 ||
			sBlk.s.lookup_table_start + sizeof(first) > sBlk.s.bytes_used) {
		ERROR("parse_exports_table: export index out of range\n");
		return FALSE;
	}

	if(read_fs_data(fd, sBlk.s.lookup_table_start, sizeof(first),
								&first) == FALSE) {
		ERROR("parse_exports_table: failed to read export index table\n");
		return FALSE;
	}
	SQUASHFS_INSWAP_LONG_LONGS(&first, 1);

	/*
	 * first stores the start of the compressed export blocks.  This by
	 * definition is also the end of the previous filesystem table - the
	 * fragment table.
	 */
	*table_start = first;

	return TRUE;
}


static int read_filesystem_tables()
{
	long long table_start;

	/* Check bytes used for sanity */
	if(sBlk.s.bytes_used < 0) {
		ERROR("read_filesystem_tables: bytes_used is negative in super block\n");
		goto corrupted;
	}

	/* Read xattrs */
	if(sBlk.s.xattr_id_table_start != SQUASHFS_INVALID_BLK) {
		/* sanity check super block contents */
		if(sBlk.s.xattr_id_table_start < 0) {
			ERROR("read_filesystem_tables: xattr id table start is negative in super block\n");
			goto corrupted;
		}

		if((sBlk.s.xattr_id_table_start >= sBlk.s.bytes_used) ||
				(sBlk.s.bytes_used - sBlk.s.xattr_id_table_start < sizeof(struct squashfs_xattr_table))) {
			ERROR("read_filesystem_tables: xattr id table start too large in super block\n");
			goto corrupted;
		}

		/*
		 * Listing modes only need the xattr table boundary and count
		 * validation, not the xattr contents; use the cheap sanity
		 * path so a corrupted xattr count cannot drive a large
		 * allocation while listing.
		 */
		sBlk.xattr_ids = read_xattrs_from_disk(fd, &sBlk.s,
					no_xattrs || lsonly || info, &table_start);
		if(sBlk.xattr_ids == 0)
			exit(1);
	} else
		table_start = sBlk.s.bytes_used;

	/* Read id lookup table */

	/* Sanity check super block contents */
	if(sBlk.s.id_table_start < 0) {
		ERROR("read_filesystem_tables: id table start is negative in super block\n");
		goto corrupted;
	}

	if(sBlk.s.id_table_start >= table_start) {
		ERROR("read_filesystem_tables: id table start too large in super block\n");
		goto corrupted;
	}

	/* there should always be at least one id */
	if(sBlk.s.no_ids == 0) {
		ERROR("read_filesystem_tables: Bad id count in super block\n");
		goto corrupted;
	}

	/*
	 * the number of ids can never be more than double the number of inodes
	 * (the maximum is a unique uid and gid for each inode).
	 */
	if(sBlk.s.no_ids > (sBlk.s.inodes * 2LL)) {
		ERROR("read_filesystem_tables: Bad id count in super block\n");
		goto corrupted;
	}

	if(read_id_table(&table_start) == FALSE)
		goto corrupted;

	/* Read exports table */
	if(sBlk.s.lookup_table_start != SQUASHFS_INVALID_BLK) {

		/* sanity check super block contents */
		if(sBlk.s.lookup_table_start < 0) {
			ERROR("read_filesystem_tables: lookup table start is negative in super block\n");
			goto corrupted;
		}

		if(sBlk.s.lookup_table_start >= table_start) {
			ERROR("read_filesystem_tables: lookup table start too large in super block\n");
			goto corrupted;
		}

		if(parse_exports_table(&table_start) == FALSE)
			goto corrupted;
	}

	/* Read fragment table */
	if(sBlk.s.fragments != 0) {

		/* Sanity check super block contents */
		if(sBlk.s.fragment_table_start < 0) {
			ERROR("read_filesystem_tables: fragment table start is negative in super block\n");
			goto corrupted;
		}

		if(sBlk.s.fragment_table_start >= table_start) {
			ERROR("read_filesystem_tables: fragment table start too large in super block\n");
			goto corrupted;
		}

		/* The number of fragments should not exceed the number of inodes */
		if(sBlk.s.fragments > sBlk.s.inodes) {
			ERROR("read_filesystem_tables: Bad fragment count in super block\n");
			goto corrupted;
		}

		if(read_fragment_table(&table_start) == FALSE)
			goto corrupted;
	}

	/* Sanity check super block directory table values */
	if(sBlk.s.directory_table_start < 0) {
		ERROR("read_filesystem_tables: directory table start is negative in super block\n");
		goto corrupted;
	}

	if(sBlk.s.directory_table_start > table_start) {
		ERROR("read_filesystem_tables: directory table start too large in super block\n");
		goto corrupted;
	}

	/* Sanity check super block inode table values */
	if(sBlk.s.inode_table_start < 0) {
		ERROR("read_filesystem_tables: inode table start is negative in super block\n");
		goto corrupted;
	}

	if(sBlk.s.inode_table_start >= sBlk.s.directory_table_start) {
		ERROR("read_filesystem_tables: inode table start too large in super block\n");
		goto corrupted;
	}

	/* Sanity check root inode */
	if(sBlk.s.root_inode < 0) {
		ERROR("read_filesystem_tables: root inode start is negative in super block\n");
		goto corrupted;
	}

	if(no_xattrs)
		sBlk.s.xattr_id_table_start = SQUASHFS_INVALID_BLK;

	alloc_index_table(0);

	return TRUE;

corrupted:
	alloc_index_table(0);

	return FALSE;
}


int read_super_4(squashfs_operations **s_ops)
{
	struct squashfs_super_block sBlk_4;

	/*
	 * Try to read a Squashfs 4 superblock
	 */
	int res = read_fs_data(fd, SQUASHFS_START,
			sizeof(struct squashfs_super_block), &sBlk_4);

	if(res == FALSE)
		return res;

	if(sBlk_4.s_magic == SQUASHFS_MAGIC_STREAMED || sBlk_4.s_magic == SQUASHFS_MAGIC_STREAMED_SWAPPED) {
		long long res = lseek(fd, 0, SEEK_END);

		if(res == -1) {
			ERROR("read_super_4: Lseek failed because %s\n", strerror(errno));
			return FALSE;
		}

		if(res < sizeof(struct squashfs_super_block))
			ERROR("read_super_4: filesystem too small, less than super block in size!\n");

		res = lseek(fd, res - sizeof(struct squashfs_super_block), SEEK_SET);
		if(res == -1) {
			ERROR("read_super_4: Lseek failed because %s\n", strerror(errno));
			return FALSE;
		}

		res = read_bytes(fd, &sBlk_4, sizeof(struct squashfs_super_block));
		if(res < sizeof(struct squashfs_super_block)) {
			ERROR("read_super_4: Read on filesystem failed\n");
			return FALSE;
		}
	}

	swap = sBlk_4.s_magic != SQUASHFS_MAGIC;
	SQUASHFS_INSWAP_SUPER_BLOCK(&sBlk_4);

	if(sBlk_4.s_magic == SQUASHFS_MAGIC && sBlk_4.s_major == 4 &&
			sBlk_4.s_minor == 0) {
		*s_ops = &ops;
		memcpy(&sBlk, &sBlk_4, sizeof(sBlk_4));

		/*
		 * Check the compression type
		 */
		comp = lookup_compressor_id(sBlk.s.compression);
		return TRUE;
	}

	return -1;
}


static long long read_xattr_ids()
{
	int res;
	struct squashfs_xattr_table id_table;

	if(sBlk.s.xattr_id_table_start == SQUASHFS_INVALID_BLK)
		return 0;

	/*
	 * Read xattr id table, containing start of xattr metadata and the
	 * number of xattrs in the file system
	 */
	res = read_fs_data(fd, sBlk.s.xattr_id_table_start, sizeof(id_table),
		&id_table);
	if(res == FALSE)
		return -1;

	SQUASHFS_INSWAP_XATTR_TABLE(&id_table);

	return id_table.xattr_ids;
}


static void squashfs_stat(char *source)
{
	time_t mkfs_time = (time_t) sBlk.s.mkfs_time;
	struct tm *t = use_localtime ? localtime(&mkfs_time) :
					gmtime(&mkfs_time);
	char *mkfs_str = asctime(t);
	long long xattr_ids = read_xattr_ids();

	if(xattr_ids == -1)
		EXIT_UNSQUASH("File system corruption detected\n");

	printf("Found a valid SQUASHFS 4:0 superblock on %s.\n", source);
	printf("Creation or last append time %s", mkfs_str ? mkfs_str :
		"failed to get time\n");
	printf("Filesystem size %llu bytes (%.2f Kbytes / %.2f Mbytes)\n",
		sBlk.s.bytes_used, sBlk.s.bytes_used / 1024.0,
		sBlk.s.bytes_used / (1024.0 * 1024.0));
	printf("Compression %s\n", comp->name);

	if(SQUASHFS_COMP_OPTS(sBlk.s.flags)) {
		char buffer[SQUASHFS_METADATA_SIZE] __attribute__ ((aligned));
		int bytes;

		if(!comp->supported)
			printf("\tCould not display compressor options, because"
				" %s compression is not supported\n",
				comp->name);
		else {
			bytes = read_block(fd, sizeof(sBlk.s), NULL, 0, buffer);
			if(bytes == 0) {
				ERROR("Failed to read compressor options\n");
				return;
			}

			compressor_display_options(comp, buffer, bytes);
		}
	}

	printf("Block size %d\n", sBlk.s.block_size);
	printf("Filesystem is %sexportable via NFS\n",
		SQUASHFS_EXPORTABLE(sBlk.s.flags) ? "" : "not ");
	printf("Inodes are %scompressed\n",
		SQUASHFS_UNCOMPRESSED_INODES(sBlk.s.flags) ? "un" : "");
	printf("Data is %scompressed\n",
		SQUASHFS_UNCOMPRESSED_DATA(sBlk.s.flags) ? "un" : "");
	printf("Uids/Gids (Id table) are %scompressed\n",
		SQUASHFS_UNCOMPRESSED_INODES(sBlk.s.flags) ||
		SQUASHFS_UNCOMPRESSED_IDS(sBlk.s.flags) ? "un" : "");

	if(SQUASHFS_NO_FRAGMENTS(sBlk.s.flags))
		printf("Fragments are not stored\n");
	else {
		printf("Fragments are %scompressed\n",
			SQUASHFS_UNCOMPRESSED_FRAGMENTS(sBlk.s.flags) ?
			"un" : "");
		printf("Tailends are %spacked into fragments\n",
			SQUASHFS_ALWAYS_FRAGMENTS(sBlk.s.flags) ? "" : "not ");
	}

	if(SQUASHFS_NO_XATTRS(sBlk.s.flags))
		printf("Xattrs are not stored\n");
	else
		printf("Xattrs are %scompressed\n",
			SQUASHFS_UNCOMPRESSED_XATTRS(sBlk.s.flags) ?  "un" : "");

	printf("Duplicates are %sremoved\n", SQUASHFS_DUPLICATES(sBlk.s.flags)
			? "" : "not ");
	printf("Number of fragments %u\n", sBlk.s.fragments);
	printf("Number of inodes %u\n", sBlk.s.inodes);
	printf("Number of ids %d\n", sBlk.s.no_ids);

	if(!SQUASHFS_NO_XATTRS(sBlk.s.flags))
		printf("Number of xattr ids %lld\n", xattr_ids);

	TRACE("sBlk.s.inode_table_start 0x%llx\n", sBlk.s.inode_table_start);
	TRACE("sBlk.s.directory_table_start 0x%llx\n", sBlk.s.directory_table_start);
	TRACE("sBlk.s.fragment_table_start 0x%llx\n", sBlk.s.fragment_table_start);
	TRACE("sBlk.s.lookup_table_start 0x%llx\n", sBlk.s.lookup_table_start);
	TRACE("sBlk.s.id_table_start 0x%llx\n", sBlk.s.id_table_start);
	TRACE("sBlk.s.xattr_id_table_start 0x%llx\n", sBlk.s.xattr_id_table_start);
}


static squashfs_operations ops = {
	.opendir = squashfs_opendir,
	.read_fragment = read_fragment,
	.init_block_list = init_block_list,
	.next_block_list = next_block_list,
	.read_inode = read_inode,
	.read_filesystem_tables = read_filesystem_tables,
	.stat = squashfs_stat
};
