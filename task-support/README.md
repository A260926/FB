Material contains unchanged LVGL core, widgets, layout, software drawing and fixed fonts from lvgl/lvgl v9.2.2, Git 7f07a129e8d77f4984fff8e623fd5be18ff42e74. See LICENCE.txt and source license headers.

Run `sh task-support/run.sh baseline` from this root. Requires a C11 compiler, make, POSIX sh and system libc/libm. Each run builds in a new temporary directory and removes it on exit. No display server, GUI toolkit SDK, network, package install or Python is involved. The headless display and real font metrics drive the original production layout.

Future implementation tests go in `task-support/target.c`, with its own main, and run through `sh task-support/run.sh target`. `fixture.h` provides basic object creation and a headless LVGL display; it supplies no new baseline alignment implementation. Original APIs and source headers remain available through lvgl.h.

Unused upstream FreeType demo asset src/libs/freetype/arial.ttf is omitted. FreeType is disabled; compiled-in Montserrat fonts are used. Optional source files remain guarded by the upstream lv_conf_internal.h feature flags.
