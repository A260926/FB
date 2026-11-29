# AX_APPEND_LINK_FLAGS([FLAG])
# Project-local fallback for environments without autoconf-archive:
# append FLAG to LDFLAGS if the linker accepts it.  Skipped silently
# when a real autoconf-archive definition is already present.
m4_ifndef([AX_APPEND_LINK_FLAGS], [
AC_DEFUN([AX_APPEND_LINK_FLAGS], [
  ax_append_save_LDFLAGS="$LDFLAGS"
  LDFLAGS="$LDFLAGS $1"
  AC_MSG_CHECKING([whether linker accepts ]$1)
  AC_LINK_IFELSE([AC_LANG_PROGRAM()],
    [AC_MSG_RESULT([yes])],
    [AC_MSG_RESULT([no])
     LDFLAGS="$ax_append_save_LDFLAGS"])
])
])
