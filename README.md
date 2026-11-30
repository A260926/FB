libass [![Coverity scan build status](https://scan.coverity.com/projects/3531/badge.svg)](https://scan.coverity.com/projects/3531) [![Build status](https://github.com/libass/libass/actions/workflows/ghci.yml/badge.svg?branch=master&event=push)](https://github.com/libass/libass/actions/workflows/ghci.yml?query=branch%3Amaster+event%3Apush)
======
libass is a portable subtitle renderer for the ASS/SSA (Advanced Substation Alpha/Substation Alpha) subtitle format. It is mostly compatible with VSFilter.

Get it
======
See [GitHub releases](https://github.com/libass/libass/releases) for the latest release 0.17.5 (released 2026-06-24).
See the [changelog](https://github.com/libass/libass/blob/master/Changelog) for a detailed list of changes.

Source code is available from our [GitHub repository](https://github.com/libass/libass).

Contact
=======
Please use the [issue tracker](https://github.com/libass/libass/issues?state=open) to report bugs or feature requests.

We have an IRC channel, too. Talk to us on [irc.libera.chat/#libass](https://web.libera.chat/#libass). Note that we cannot be online all the time and we cannot answer IRC questions if you leave the channel. Even if you do not get an immediate response, keep your IRC client open, and we will eventually get back to you.

Building
========

libass offers two build systems to choose from: Autotools and Meson.

Autotools is preferred for development since it integrates with our testing
infrastructure and is feature-complete on all platforms supported by Autotools.  
If you are packaging libass for distribution, Autotools is recommended;
when packaging for Windows Meson should work equally well.

Meson lacks integration with testing infrastructure, but works otherwise well on
Windows. It is suited for static-only builds on any platform well supported by
Meson and as a Meson subproject.
Notably, Meson supports MSVC and generation of VS project files.

Macro defines
-------------

Unless developing libass there’s usually no need to manually define macros
and there are no stability guarantees for these manual defines.

- `DEBUG_LEVEL=0..3`
  - `0` use the default set of asserts; implied if macro is not defined at all
  - `1` enable additional asserts that may mildly impact performance
  - `2` enable additional asserts that may seriously impact performance
  - `3` additionally assert assumptions usually pledged to the compiler for optimization purposes

Local-plane karaoke (`ass_set_karaoke_local`)
---------------------------------------------

`void ass_set_karaoke_local(ASS_Renderer *renderer, int enabled)` toggles a
per-renderer mode for the `\kf` karaoke fill split. It is **disabled by
default**; while disabled every frame is bit-for-bit identical to a build
without the feature, and `\k`, `\ko`, karaoke timing and ordinary subtitles
behave exactly as before.

When enabled, only the **fill color assignment of `\kf`** changes. Outlines,
shadows, glyph geometry, blur and alpha are untouched.

- In legacy mode the two fill colors are separated by a vertical line in
  screen coordinates, and the primary/secondary colors are swapped for a
  `\frz` angle between 90 and 270 degrees.
- In local mode the color boundary is a single vertical line defined on the
  **untransformed text plane** of each karaoke word. It is carried through
  the same transform as every glyph — `\fscx/\fscy` scale, `\fax/\fay`
  shear, `\frz`, `\frx/\fry` and the perspective projection. For each fill
  pixel the screen pixel center is inverse-mapped through its source
  glyph’s own projective matrix: when the resulting local `x` is below the
  boundary the pixel uses the primary color, otherwise the secondary color.
  No angle-based color swap is performed.

Coordinate and timing conventions:

- Progress still uses each syllable’s shaped horizontal advance and the
  time relative to the Dialogue start, exactly like legacy `\kf`.
- The boundary coordinate lives on the glyph’s local text plane in FreeType
  26.6 fixed-point units, relative to the glyph origin — the same space the
  glyph outline and its transform matrix use.
- All glyphs of one syllable share one text-plane progress line; different
  syllables, different in-syllable transforms and bidirectional runs are
  classified through their own planes rather than from the final bitmap
  bounding box.
- At the start time a word is entirely secondary and at the end time
  entirely primary.

Cached glyph and composite bitmaps remain shared and are never modified in
place: the split produces private per-frame coverage masks, and coverage is
conserved (the primary and secondary masks merge to the single-color
coverage, including after rectangular, vector and inverse clipping).
Toggling the switch, seeking backwards or interleaving two renderers each
produce the correct frame and change notification immediately.

Information about the ASS format:
=================================
- [ASS format overview](https://github.com/libass/libass/wiki/ASS-File-Format-Guide)
- [ASS override tags (Aegisub manual)](http://docs.aegisub.org/latest/ASS_Tags/)
- [VSFilter source code (Guliverkli2)](http://sourceforge.net/p/guliverkli2/code/HEAD/tree/src/subtitles/)

Other ASS/SSA implementations:
==============================
- VSFilter:
  - [xy-VSFilter/XySubFilter](https://github.com/Cyberbeing/xy-VSFilter/)
    - [pfmod](https://github.com/pinterf/xy-VSFilter/)
  - VSFilter in [MPC-HC](https://github.com/clsid2/mpc-hc/tree/develop/src/filters/transform/VSFilter/)
  - [VSFilterMod](https://code.google.com/archive/p/vsfiltermod/) with custom format extensions (defunct, subsumed by forks)
    - [sorayuki fork](https://github.com/sorayuki/VSFilterMod/) with some bugfixes (defunct)
    - various forks focussing on internal use
  - [Threaded VSFilter](https://code.google.com/p/threaded-vsfilter/) (defunct)
  - VSFilter in [Guliverkli2](http://sourceforge.net/projects/guliverkli2/) (defunct, subsumed by all of the above)
  - VSFilter in [guliverkli](http://sourceforge.net/projects/guliverkli/) (defunct, forked as Guliverkli2)
- [ffdshow](http://ffdshow-tryout.sourceforge.net/) (defunct)
- [Perian](https://github.com/MaddTheSane/perian) (defunct)
- [asa](https://web.archive.org/web/20110906033709/http://asa.diac24.net/) (defunct)
- [libjass](https://github.com/Arnavion/libjass) (defunct)
- [ASS.js](https://github.com/weizhenye/ASS)

Packaging status
================

[![Packaging status](https://repology.org/badge/vertical-allrepos/libass.svg?columns=3&header=libass&exclude_unsupported=1)](https://repology.org/project/libass/versions)
