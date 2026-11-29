/* Build probe: run the upstream index-pack example on its existing fixture. */
#include <git2.h>
#include <stdio.h>
#include <string.h>
extern int lg2_index_pack(git_repository *, int, char **);
static int check_blob(git_odb *odb, const unsigned char *bytes, size_t len) {
  git_oid oid;
  git_odb_object *obj = NULL;
  int valid;
  if (git_odb_hash(&oid, bytes, len, GIT_OBJECT_BLOB) < 0 ||
      git_odb_read(&obj, odb, &oid) < 0) return 1;
  valid = git_odb_object_type(obj) == GIT_OBJECT_BLOB &&
          git_odb_object_size(obj) == len &&
          memcmp(git_odb_object_data(obj), bytes, len) == 0;
  git_odb_object_free(obj);
  return !valid;
}
int main(int argc, char **argv) {
  static const unsigned char first[] = {7, 0};
  static const unsigned char middle[] = {7, 62};
  static const unsigned char last[] = {'f', 'o', 'o'};
  git_odb *odb = NULL;
  char *args[2];
  int rc;
  if (argc != 3 || git_libgit2_init() < 0) return 2;
  args[0] = "index-pack"; args[1] = argv[1];
  rc = lg2_index_pack(NULL, 2, args);
  if (rc == 0) rc = git_odb_open(&odb, argv[2]);
  if (rc == 0) rc = check_blob(odb, first, sizeof first) |
                    check_blob(odb, middle, sizeof middle) |
                    check_blob(odb, last, sizeof last);
  if (rc == 0) puts("PACK_BASELINE objects=3 known_bytes=7 content=verified");
  else {
    const git_error *err = git_error_last();
    fprintf(stderr, "baseline failed: %s\n", err ? err->message : "content mismatch");
  }
  git_odb_free(odb);
  git_libgit2_shutdown();
  return rc == 0 ? 0 : 1;
}
