# AX_APPEND_COMPILE_FLAGS([FLAG])
# Project-local fallback for environments without autoconf-archive:
# append FLAG to CFLAGS if the C compiler accepts it.  Skipped silently
# when a real autoconf-archive definition is already present.
m4_ifndef([AX_APPEND_COMPILE_FLAGS], [
AC_DEFUN([AX_APPEND_COMPILE_FLAGS], [
  AC_LANG_PUSH([C])
  ax_append_save_CFLAGS="$CFLAGS"
  CFLAGS="$CFLAGS $1"
  AC_MSG_CHECKING([whether C compiler accepts ]$1)
  AC_COMPILE_IFELSE([AC_LANG_PROGRAM()],
    [AC_MSG_RESULT([yes])],
    [AC_MSG_RESULT([no])
     CFLAGS="$ax_append_save_CFLAGS"])
  AC_LANG_POP([C])
])
])
