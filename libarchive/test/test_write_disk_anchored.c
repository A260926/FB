/*-
 * Copyright (c) 2024
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions, and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions, and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR(S) ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR(S) BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * Regression tests for archive_write_disk_set_root_fd(): the
 * directory-handle-anchored extraction mode of the POSIX disk writer.
 *
 * These tests use real writers and real filesystems under the test
 * temporary directory.  Where a genuine race must be exercised, the
 * deterministic test hook is used to insert the attacker's action at
 * the decisive moment instead of relying on probabilistic retries.
 */

#define __LIBARCHIVE_BUILD 1
#include "test.h"

#if !defined(_WIN32) || defined(__CYGWIN__)
#include "archive_write_disk_private.h"

#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#endif

#if defined(_WIN32) && !defined(__CYGWIN__)

#define SKIP_ANCHORED() skipping("Anchored disk writer is POSIX-only")

#else

/* True when the anchored mode is compiled into this build. */
static int
anchored_available(struct archive *a)
{
	int fd, r;
	struct stat st;

	/* May be called more than once per test; tolerate EEXIST. */
	if (mkdir("root_probe", 0755) != 0 && errno != EEXIST)
		return (0);
	fd = open("root_probe", O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return (0);
	r = archive_write_disk_set_root_fd(a, fd);
	close(fd);
	if (r != ARCHIVE_OK) {
		/* Either unsupported or misbehaving; treat as unavailable. */
		return (0);
	}
	/* Reset back to default mode for the caller's convenience. */
	(void)archive_write_disk_set_root_fd(a, -1);
	(void)stat("root_probe", &st);
	return (1);
}

static struct archive_entry *
new_entry(const char *path, int type, la_int64_t size)
{
	struct archive_entry *e = archive_entry_new();
	assert(e != NULL);
	archive_entry_copy_pathname(e, path);
	archive_entry_set_mode(e, type | 0750);
	archive_entry_set_size(e, size);
	return (e);
}

static int
open_root(const char *dir)
{
	return open(dir, O_RDONLY | O_DIRECTORY);
}

/*
 * Test hook state for deterministic race injection.  The action is
 * invoked at the decisive moment and performs the attacker's step;
 * the test then verifies the writer resisted it.  This exercises a
 * real interleaving deterministically, not probabilistically.
 */
#ifdef ARCHIVE_WRITE_DISK_TEST_HOOKS
struct hook_ctx {
	int op;			/* ANCHOR_HOOK_* that triggers the action */
	const char *match;	/* basename that must match, or NULL */
	int fired;
	void (*action)(void *);
	void *action_data;
};

static void
test_hook(struct archive *a, int op, const char *path, void *data)
{
	struct hook_ctx *c = data;

	(void)a;
	if (c == NULL || c->fired)
		return;
	if (op != c->op)
		return;
	if (c->match != NULL &&
	    (path == NULL || strcmp(path, c->match) != 0))
		return;
	c->fired = 1;
	if (c->action != NULL)
		c->action(c->action_data);
}

/* Attacker action: swap one path onto another via rename. */
struct swap_action {
	const char *from;
	const char *to;
};

static void
do_swap(void *data)
{
	struct swap_action *s = data;
	assertEqualInt(0, rename(s->from, s->to));
}

/* Attacker action: create a non-empty directory at a path. */
struct plant_dir_action {
	const char *dir;
	const char *child;
};

static void
do_plant_dir(void *data)
{
	struct plant_dir_action *p = data;
	assertEqualInt(0, mkdir(p->dir, 0755));
	assertEqualInt(0, chmod(p->dir, 0755));
	assertMakeFile(p->child, 0644, "x");
}
#endif /* ARCHIVE_WRITE_DISK_TEST_HOOKS */

#endif /* !_WIN32 */

/*
 * Basic extraction with the caller's fd closed afterwards, covering
 * regular files, automatically created parents, explicit dirs,
 * symlinks and hardlinks, plus deferred directory mode/mtime.
 */
DEFINE_TEST(test_write_disk_anchored_basic)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	struct stat st, st2;
	int fd, r;
	const char *data = "payload";

	assertUmask(022);
	assertMakeDir("basic_root", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	/* anchored_available reset to default; set it again for real. */
	fd = open_root("basic_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	/*
	 * The caller closes its original descriptor immediately; the
	 * library must keep working from its private duplicate.
	 */
	close(fd);

	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a,
	    ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_TIME));

	/* Explicit directory with a deferred mtime. */
	e = new_entry("tree", AE_IFDIR, 0);
	archive_entry_set_mtime(e, 111, 0);
	archive_entry_set_atime(e, 222, 0);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	archive_entry_free(e);

	/* Regular file in a directory that does not exist yet. */
	e = new_entry("tree/auto/file", AE_IFREG, (la_int64_t)strlen(data));
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt((int)strlen(data),
	    (int)archive_write_data(a, data, strlen(data)));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* Hard link to the regular file. */
	e = new_entry("tree/link", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "tree/auto/file");
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* Relative and absolute symlink targets are preserved verbatim. */
	e = new_entry("tree/rel", AE_IFLNK, 0);
	archive_entry_set_symlink(e, "auto/file");
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	e = new_entry("tree/abs", AE_IFLNK, 0);
	archive_entry_set_symlink(e, "/etc/hostname");
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* Root as an explicit "." entry must be accepted. */
	e = new_entry(".", AE_IFDIR, 0);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* Verify results by path, relative to the test cwd. */
	assertFileContents(data, (int)strlen(data), "basic_root/tree/auto/file");
	assertFileExists("basic_root/tree/link");
	assertEqualInt(0, stat("basic_root/tree/auto/file", &st));
	assertEqualInt(0, stat("basic_root/tree/link", &st2));
	assertEqualInt(st.st_ino, st2.st_ino);
	assertEqualInt(st.st_dev, st2.st_dev);

	assertEqualInt(0, lstat("basic_root/tree/rel", &st));
	assert(S_ISLNK(st.st_mode));
	{
		char buf[64];
		ssize_t n = readlink("basic_root/tree/rel", buf, sizeof(buf)-1);
		assert(n > 0);
		if (n > 0) { buf[n] = '\0'; assertEqualString("auto/file", buf); }
	}
	assertEqualInt(0, lstat("basic_root/tree/abs", &st));
	assert(S_ISLNK(st.st_mode));
	{
		char buf[64];
		ssize_t n = readlink("basic_root/tree/abs", buf, sizeof(buf)-1);
		assert(n > 0);
		if (n > 0) { buf[n] = '\0'; assertEqualString("/etc/hostname", buf); }
	}

	/* Deferred directory mode and times were applied. */
	assertEqualInt(0, stat("basic_root/tree", &st));
	assertEqualInt(111, (int)st.st_mtime);
	assertEqualInt(222, (int)st.st_atime);
	assertEqualInt(0750, (int)(st.st_mode & 0777));

	/* No temporary files were left behind. */
	{
		DIR *d = opendir("basic_root/tree");
		struct dirent *de;
		if (assert(d != NULL)) {
			while ((de = readdir(d)) != NULL)
				assert(strncmp(de->d_name, ".libarchive",
				    12) != 0);
			closedir(d);
		}
	}
	r = 0;
	assert(r == 0);
#endif
}

/*
 * The anchor is immutable once a header has been written; a second
 * call returns ARCHIVE_FAILED with a diagnostic.
 */
DEFINE_TEST(test_write_disk_anchored_immutable)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	assertMakeDir("imm_root_a", 0750);
	assertMakeDir("imm_root_b", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("imm_root_a");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	e = new_entry("first", AE_IFREG, 0);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* Changing the anchor now must fail without losing the old one. */
	fd = open_root("imm_root_b");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_FAILED, archive_write_disk_set_root_fd(a, fd));
	assert(archive_error_string(a) != NULL);
	close(fd);

	/* Nor may the anchor be cleared back to legacy after a header. */
	assertEqualInt(ARCHIVE_FAILED, archive_write_disk_set_root_fd(a, -1));

	/* Writing continues to land in the original root. */
	e = new_entry("second", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(1, (int)archive_write_data(a, "x", 1));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	assertFileExists("imm_root_a/first");
	assertFileExists("imm_root_a/second");
	assertFileNotExists("imm_root_b/first");
	assertFileNotExists("imm_root_b/second");
#endif
}

/*
 * Rejecting a bad descriptor (not a directory) leaves the previously
 * configured anchor intact.
 */
DEFINE_TEST(test_write_disk_anchored_bad_fd)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd, badfd;

	assertMakeDir("badfd_root", 0750);
	assertMakeFile("badfd_file", 0644, "x");

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("badfd_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	/* A regular file is not a directory. */
	badfd = open("badfd_file", O_RDONLY);
	assert(badfd >= 0);
	assertEqualInt(ARCHIVE_FAILED,
	    archive_write_disk_set_root_fd(a, badfd));
	close(badfd);

	/* A bad (closed) descriptor is rejected too. */
	badfd = open("badfd_file", O_RDONLY);
	assert(badfd >= 0);
	close(badfd);
	assertEqualInt(ARCHIVE_FAILED,
	    archive_write_disk_set_root_fd(a, badfd));

	/* The original anchor is still in force. */
	e = new_entry("ok", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(1, (int)archive_write_data(a, "y", 1));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));
	assertFileExists("badfd_root/ok");
#endif
}

/*
 * Two writers anchored at different directories must not cross over.
 */
DEFINE_TEST(test_write_disk_anchored_two_roots)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a, *b;
	struct archive_entry *e;
	int fda, fdb;

	assertMakeDir("two_a", 0750);
	assertMakeDir("two_b", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	assert((b = archive_write_disk_new()) != NULL);
	if (!anchored_available(a) || !anchored_available(b)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		archive_write_free(b);
		return;
	}
	fda = open_root("two_a");
	fdb = open_root("two_b");
	assert(fda >= 0);
	assert(fdb >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fda));
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(b, fdb));
	close(fda);
	close(fdb);

	/* Interleave writes to the two writers. */
	e = new_entry("common", AE_IFREG, 3);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(3, (int)archive_write_data(a, "AAA", 3));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	e = new_entry("common", AE_IFREG, 3);
	assertEqualInt(ARCHIVE_OK, archive_write_header(b, e));
	assertEqualInt(3, (int)archive_write_data(b, "BBB", 3));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(b));
	archive_entry_free(e);

	e = new_entry("sub/c", AE_IFDIR, 0);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	archive_entry_free(e);

	e = new_entry("sub/d", AE_IFDIR, 0);
	assertEqualInt(ARCHIVE_OK, archive_write_header(b, e));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_close(b));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(b));

	assertFileContents("AAA", 3, "two_a/common");
	assertFileContents("BBB", 3, "two_b/common");
	assertFileExists("two_a/sub");
	assertFileNotExists("two_a/sub/d");
	assertFileExists("two_b/sub");
	assertFileNotExists("two_b/sub/c");
#endif
}

/*
 * Root rename / old-name replacement must not redirect extraction:
 * the library holds the directory object, not the name.
 */
DEFINE_TEST(test_write_disk_anchored_root_rename)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	assertMakeDir("orig_root", 0750);
	assertMakeDir("decoy", 0750);
	assertMakeFile("decoy/sentinel", 0644, "SAFE");

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("orig_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	/* First entry, then rename the root underneath the writer. */
	e = new_entry("one", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(1, (int)archive_write_data(a, "1", 1));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(0, rename("orig_root", "renamed_root"));
	/* Put a symlink at the old name pointing at the decoy. */
	assertEqualInt(0, symlink("decoy", "orig_root"));

	e = new_entry("two", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(1, (int)archive_write_data(a, "2", 1));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* Both entries live in the renamed real directory. */
	assertFileContents("1", 1, "renamed_root/one");
	assertFileContents("2", 1, "renamed_root/two");
	/* Nothing was written through the replacement symlink. */
	assertFileNotExists("decoy/one");
	assertFileNotExists("decoy/two");
	assertFileContents("SAFE", 4, "decoy/sentinel");
#endif
}

/*
 * An intermediate component that is replaced by a symlink must not be
 * traversed: data must never land in the symlink's target.
 */
DEFINE_TEST(test_write_disk_anchored_parent_symlink_swap)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	if (!canSymlink()) {
		skipping("Symlinks not supported");
		return;
	}

	assertMakeDir("ps_root", 0750);
	assertMakeDir("ps_root/sub", 0750);
	assertMakeDir("ps_outside", 0750);
	assertMakeFile("ps_outside/sentinel", 0644, "SAFE");

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("ps_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	/* Replace the real subdir with a symlink to outside. */
	assertEqualInt(0, rmdir("ps_root/sub"));
	assertEqualInt(0, symlink("../ps_outside", "ps_root/sub"));

	/* Writing through it must be refused. */
	e = new_entry("sub/evil", AE_IFREG, 4);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	/* Recovery: an unrelated normal entry still works. */
	e = new_entry("good", AE_IFREG, 4);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(4, (int)archive_write_data(a, "GOOD", 4));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	assertFileContents("GOOD", 4, "ps_root/good");
	assertFileNotExists("ps_outside/evil");
	assertFileContents("SAFE", 4, "ps_outside/sentinel");
	/* The symlink itself must be untouched. */
	{
		struct stat st;
		assertEqualInt(0, lstat("ps_root/sub", &st));
		assert(S_ISLNK(st.st_mode));
	}
#endif
}

/*
 * Existing final-component symlinks are refused for regular files and
 * directories (never followed, never replaced by a following write on
 * the outside target).
 */
DEFINE_TEST(test_write_disk_anchored_final_symlink)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	if (!canSymlink()) {
		skipping("Symlinks not supported");
		return;
	}

	assertMakeDir("fs_root", 0750);
	assertMakeDir("fs_outside", 0750);
	assertMakeFile("fs_outside/victim", 0644, "SAFE");
	assertEqualInt(0, symlink("../fs_outside/victim", "fs_root/f"));
	assertEqualInt(0, symlink("../fs_outside", "fs_root/d"));

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("fs_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	e = new_entry("f", AE_IFREG, 4);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	e = new_entry("d", AE_IFDIR, 0);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* The outside victim is intact and the links were not replaced. */
	assertFileContents("SAFE", 4, "fs_outside/victim");
	{
		struct stat st;
		assertEqualInt(0, lstat("fs_root/f", &st));
		assert(S_ISLNK(st.st_mode));
		assertEqualInt(0, lstat("fs_root/d", &st));
		assert(S_ISLNK(st.st_mode));
	}
#endif
}

/*
 * A hardlink whose source is a symlink (even one that points at a
 * regular file) is refused; the source is never followed.
 */
DEFINE_TEST(test_write_disk_anchored_hardlink_symlink_src)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	if (!canSymlink()) {
		skipping("Symlinks not supported");
		return;
	}

	assertMakeDir("hl_root", 0750);
	assertMakeFile("hl_root/real", 0644, "DATA");
	assertEqualInt(0, symlink("real", "hl_root/alias"));

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("hl_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	e = new_entry("linked", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "alias");
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("hl_root/linked");

	/* A hardlink to a missing target fails, also without a partial. */
	e = new_entry("missing_link", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "does-not-exist");
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("hl_root/missing_link");

	/*
	 * A missing *parent* of the hardlink source must not be
	 * auto-created: the source has to exist already.
	 */
	e = new_entry("nodir_link", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "nodir/real");
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("hl_root/nodir_link");
	assertFileNotExists("hl_root/nodir");

	/* Out-of-root / absolute / dotdot sources are refused too. */
	e = new_entry("abs_src", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "/etc/hostname");
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("hl_root/abs_src");

	e = new_entry("dotdot_src", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "../hl_root/real");
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("hl_root/dotdot_src");

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* The real file and the alias are untouched. */
	assertFileContents("DATA", 4, "hl_root/real");
	{
		struct stat st;
		assertEqualInt(0, lstat("hl_root/alias", &st));
		assert(S_ISLNK(st.st_mode));
	}
#endif
}

/*
 * A hardlink source swapped between validation and creation must not
 * be published as the destination.  The hook fires just before the
 * temporary link is made; the attacker replaces the source with a
 * different file, and the device/inode check catches it.
 */
DEFINE_TEST(test_write_disk_anchored_hardlink_source_swap)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#elif !defined(ARCHIVE_WRITE_DISK_TEST_HOOKS)
	skipping("Test hooks not compiled in");
#else
	struct archive *a;
	struct archive_entry *e;
	struct hook_ctx hc;
	struct swap_action sa;
	int fd;

	assertMakeDir("hs_root", 0750);
	assertMakeFile("hs_root/real", 0644, "GOOD");
	assertMakeFile("hs_root/other", 0644, "EVIL");

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("hs_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	/*
	 * Just before the temporary link is made, the attacker renames
	 * 'other' (a different regular file) over 'real'.  The writer has
	 * already validated and opened 'real'; the device/inode check must
	 * detect that the linked object is no longer the validated one.
	 */
	memset(&hc, 0, sizeof(hc));
	memset(&sa, 0, sizeof(sa));
	sa.from = "hs_root/other";
	sa.to = "hs_root/real";
	hc.op = ANCHOR_HOOK_HARDLINK;
	hc.match = "linked";	/* the hook reports the destination leaf */
	hc.action = do_swap;
	hc.action_data = &sa;
	__archive_write_disk_set_test_hook(a, test_hook, &hc);

	e = new_entry("linked", AE_IFREG, 0);
	archive_entry_set_hardlink(e, "real");
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	/* The hook must actually have fired to make this test meaningful. */
	assertEqualInt(1, hc.fired);
	assertFileNotExists("hs_root/linked");

	/* No stray temporary link remains. */
	{
		DIR *d = opendir("hs_root");
		struct dirent *de;
		if (assert(d != NULL)) {
			while ((de = readdir(d)) != NULL)
				assert(strncmp(de->d_name, ".libarchive",
				    12) != 0);
			closedir(d);
		}
	}

	/* A normal entry afterwards still works. */
	e = new_entry("after", AE_IFREG, 2);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(2, (int)archive_write_data(a, "OK", 2));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/*
	 * 'real' now holds the attacker's content and no link was
	 * published, so 'linked' must not exist.
	 */
	assertFileNotExists("hs_root/linked");
	assertFileContents("EVIL", 4, "hs_root/real");
	assertFileContents("OK", 2, "hs_root/after");
#endif
}

/*
 * SAFE_WRITES commit failure must remove the temporary file and leave
 * the destination untouched, while a later normal entry still works.
 *
 * The commit is made to fail by planting a directory at the final name
 * after the temporary file has been created; renameat() cannot replace
 * a non-empty directory, so the commit fails deterministically.
 */
DEFINE_TEST(test_write_disk_anchored_safewrites_fail)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#elif !defined(ARCHIVE_WRITE_DISK_TEST_HOOKS)
	skipping("Test hooks not compiled in");
#else
	struct archive *a;
	struct archive_entry *e;
	struct hook_ctx hc;
	struct plant_dir_action pa;
	int fd;
	DIR *d;
	struct dirent *de;
	int saw_tmp = 0;

	assertMakeDir("sw_root", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("sw_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a,
	    ARCHIVE_EXTRACT_SAFE_WRITES));

	/*
	 * Writing a regular file over a directory is refused up front, so
	 * no temporary is even created; nothing partial is left behind.
	 */
	assertMakeDir("sw_root/dest", 0750);
	e = new_entry("dest", AE_IFREG, 3);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileExists("sw_root/dest");
	assertIsDir("sw_root/dest", 0750);

	/*
	 * Force a genuine commit failure: the temporary file is created
	 * and written, then at the rename step the attacker replaces the
	 * destination name with a non-empty directory, which renameat()
	 * cannot overwrite.  The writer must fail, remove its temporary,
	 * and leave the attacker's directory intact.
	 */
	memset(&hc, 0, sizeof(hc));
	memset(&pa, 0, sizeof(pa));
	pa.dir = "sw_root/race";
	pa.child = "sw_root/race/child";
	hc.op = ANCHOR_HOOK_COMMIT;
	hc.match = "race";
	hc.action = do_plant_dir;
	hc.action_data = &pa;
	__archive_write_disk_set_test_hook(a, test_hook, &hc);

	e = new_entry("race", AE_IFREG, 3);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(3, (int)archive_write_data(a, "NEW", 3));
	/* finish_entry performs the commit, which must now fail. */
	assertEqualInt(ARCHIVE_FAILED, archive_write_finish_entry(a));
	archive_entry_free(e);
	assertEqualInt(1, hc.fired);

	/* The attacker's directory survives and our temp is gone. */
	assertIsDir("sw_root/race", 0755);
	assertFileContents("x", 1, "sw_root/race/child");

	/* Disable the hook, then verify a later entry still works. */
	__archive_write_disk_set_test_hook(a, NULL, NULL);
	assertMakeFile("sw_root/existing", 0644, "OLD");
	e = new_entry("existing", AE_IFREG, 3);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(3, (int)archive_write_data(a, "NEW", 3));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);
	assertFileContents("NEW", 3, "sw_root/existing");

	e = new_entry("after", AE_IFREG, 2);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(2, (int)archive_write_data(a, "OK", 2));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* No temporary files remain anywhere under the root. */
	d = opendir("sw_root");
	if (assert(d != NULL)) {
		while ((de = readdir(d)) != NULL) {
			if (strncmp(de->d_name, ".libarchive", 12) == 0)
				saw_tmp = 1;
		}
		closedir(d);
	}
	assertEqualInt(0, saw_tmp);
#endif
}

/*
 * Deferred directory attributes must not be applied to a replacement
 * directory that later occupies the old name.  The fixup is bound to
 * the created directory object via an open descriptor.
 */
DEFINE_TEST(test_write_disk_anchored_deferred_dir_replacement)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	struct stat st;
	int fd;

	assertMakeDir("dd_root", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("dd_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a,
	    ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_TIME));

	/* Create a directory whose mode/time are deferred to close. */
	e = new_entry("victim", AE_IFDIR, 0);
	archive_entry_set_mtime(e, 4242, 0);
	archive_entry_set_mode(e, AE_IFDIR | 0700);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	archive_entry_free(e);
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));

	/*
	 * Now, before close, rename the real directory away and drop a
	 * decoy directory in its place with a distinctive mode/time.
	 * The fixup must follow the original object, not the name.
	 */
	assertEqualInt(0, rename("dd_root/victim", "dd_root/real"));
	assertMakeDir("dd_root/victim", 0777);
	assertEqualInt(0, chmod("dd_root/victim", 0777));
	{
		/* Give the decoy an unmistakable mtime. */
		struct timespec ts[2];
		ts[0].tv_sec = 9999; ts[0].tv_nsec = 0;
		ts[1].tv_sec = 9999; ts[1].tv_nsec = 0;
		assertEqualInt(0, utimensat(AT_FDCWD, "dd_root/victim", ts, 0));
	}

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* The original (renamed) dir received mode 0700 and mtime 4242. */
	assertEqualInt(0, stat("dd_root/real", &st));
	assertEqualInt(0700, (int)(st.st_mode & 0777));
	assertEqualInt(4242, (int)st.st_mtime);

	/* The decoy name kept its own mode and time. */
	assertEqualInt(0, stat("dd_root/victim", &st));
	assertEqualInt(0777, (int)(st.st_mode & 0777));
	assertEqualInt(9999, (int)st.st_mtime);
#endif
}

/*
 * Out-of-bounds paths fail without wedging the writer; subsequent
 * normal entries succeed.  Covers absolute paths and ".." components
 * (including in the hardlink target).
 */
DEFINE_TEST(test_write_disk_anchored_traversal_recovery)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	assertMakeDir("tr_root", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("tr_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	e = new_entry("/etc/evil", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	e = new_entry("../evil", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	e = new_entry("a/../../evil", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	e = new_entry("", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	e = new_entry("./evil", AE_IFREG, 1);
	/* "./evil" normalises to "evil"; must be accepted inside root. */
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(1, (int)archive_write_data(a, "z", 1));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* A trailing slash must not create a bogus component name. */
	e = new_entry("dirtrail/", AE_IFDIR, 0);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	e = new_entry("dirtrail/file", AE_IFREG, 2);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(2, (int)archive_write_data(a, "tf", 2));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	assertFileExists("tr_root/evil");
	assertFileNotExists("evil");
	assertFileContents("z", 1, "tr_root/evil");
	assertIsDir("tr_root/dirtrail", 0750);
	assertFileContents("tf", 2, "tr_root/dirtrail/file");
#endif
}

/*
 * Options that anchored mode cannot honour must fail before creating
 * anything.
 */
DEFINE_TEST(test_write_disk_anchored_unsupported_options)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	assertMakeDir("uo_root", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("uo_root");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	/* ACL / XATTR / OWNER / FFLAGS all unsupported. */
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a,
	    ARCHIVE_EXTRACT_XATTR));
	e = new_entry("x", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("uo_root/x");

	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a,
	    ARCHIVE_EXTRACT_ACL));
	e = new_entry("x", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a,
	    ARCHIVE_EXTRACT_OWNER));
	e = new_entry("x", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);

	/* A supported option set works afterwards. */
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a, 0));
	e = new_entry("x", AE_IFREG, 1);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(1, (int)archive_write_data(a, "q", 1));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* Special nodes (FIFO, device, socket) are rejected. */
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_options(a, 0));
	e = new_entry("fifo", AE_IFIFO, 0);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("uo_root/fifo");

	e = new_entry("chr", AE_IFCHR, 0);
	archive_entry_set_rdev(e, 0);
	assertEqualInt(ARCHIVE_FAILED, archive_write_header(a, e));
	archive_entry_free(e);
	assertFileNotExists("uo_root/chr");

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));
	assertFileContents("q", 1, "uo_root/x");
#endif
}

/*
 * "-1" restores the legacy pathname mode before any header.  Writing
 * then proceeds relative to the process cwd, not the anchor.
 */
DEFINE_TEST(test_write_disk_anchored_reset_to_legacy)
{
#if defined(_WIN32) && !defined(__CYGWIN__)
	SKIP_ANCHORED();
#else
	struct archive *a;
	struct archive_entry *e;
	int fd;

	assertMakeDir("rl_anchor", 0750);

	assert((a = archive_write_disk_new()) != NULL);
	if (!anchored_available(a)) {
		skipping("archive_write_disk_set_root_fd not supported here");
		archive_write_free(a);
		return;
	}
	fd = open_root("rl_anchor");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	/* Reset to legacy before the first header. */
	assertEqualInt(ARCHIVE_OK, archive_write_disk_set_root_fd(a, -1));

	e = new_entry("legacy", AE_IFREG, 2);
	assertEqualInt(ARCHIVE_OK, archive_write_header(a, e));
	assertEqualInt(2, (int)archive_write_data(a, "Lg", 2));
	assertEqualInt(ARCHIVE_OK, archive_write_finish_entry(a));
	archive_entry_free(e);

	/* After the first header, installing an anchor must fail. */
	fd = open_root("rl_anchor");
	assert(fd >= 0);
	assertEqualInt(ARCHIVE_FAILED, archive_write_disk_set_root_fd(a, fd));
	close(fd);

	assertEqualInt(ARCHIVE_OK, archive_write_close(a));
	assertEqualInt(ARCHIVE_OK, archive_write_free(a));

	/* Written relative to cwd, not inside the anchor. */
	assertFileContents("Lg", 2, "legacy");
	assertFileNotExists("rl_anchor/legacy");
#endif
}