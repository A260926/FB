# libtsm Release News

## CHANGES WITH 4.4.0:
### New features
* Implement DECCRA (Copy Rectangular Area): the `CSI Pt;Pl;Pb;Pr;Pps;Ptd;Pld;Ppd $ v`
  control sequence copies a rectangular region of the active buffer to another
  location without re-emitting the text. The new `tsm_screen_copy_rectangle()`
  API performs the same operation directly. Coordinates are 1-based and
  inclusive; omitted or zero origins default to 1 and the source bottom/right
  default to the last row/column of the effective area. With DECOM set, row
  parameters are relative to the scroll margins while columns stay relative to
  the left screen edge. Page parameters 0 and 1 both select the active buffer
  and any larger value, or more than eight parameters, rejects the whole
  sequence. The source is snapshotted before writing, so overlapping copies use
  the pre-copy contents; wide characters split by a region boundary become
  width-1 blanks with their source attributes and partially overwritten wide
  destination characters have their out-of-region half cleared the same way.
  Cell attributes including protect are copied, protected cells do not block
  the overwrite, and the cursor, pending wrap state and current pen are
  unchanged.

## CHANGES WITH 4.3.0:
### New features
* Add OSC 4, 10 and 11 support (only read color, not set it) https://github.com/Aetf/libtsm/pull/55
* Add a new API, tsm_screen_selection_word() to select a word at a given position https://github.com/Aetf/libtsm/pull/54

## CHANGES WITH 4.2.0:
### New features
* Add shift arrow keys by @michael-oberpriller in https://github.com/Aetf/libtsm/pull/46
* Convert to Meson by @kdj0c in https://github.com/Aetf/libtsm/pull/45

### Bug fixes
* Fix github CI, after renaming develop to main by @kdj0c in https://github.com/Aetf/libtsm/pull/47
* Meson: fix version-script by @kdj0c in https://github.com/Aetf/libtsm/pull/49
* Readme.md: Fix build status branch name by @kdj0c in https://github.com/Aetf/libtsm/pull/50
* Fix CI on MacOS by @kdj0c in https://github.com/Aetf/libtsm/pull/52


## CHANGES WITH 4.1.0:
### New features!
 * Make backspace key configurable (#23)
 * Add mouse support (#29)
 * Add getters for scrollback buffer line count and position (#32)
 * Add new VGA palette, same as kernel VT (#38)
 * Add ECMA-48 CSI sequences `\E[nE` and `\E[nF` (#39)

### Bug fixes
 * Rewrite of tsm_screen_selection_copy (#36)
 * Fix a memleak in tsm_screen_unref (#35)
 * Check for nullptr in tsm_vte_get_flags (#31)
 * Fix DECRQM SRM request (#30)
 * Fix build on macOS (#24)
 * Fix wrong background color of new cells after resize (#21)
 * Fix path in pkg-config file
