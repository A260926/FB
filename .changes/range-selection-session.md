---
type: feature
---
Add an opt-in `rangeSelection="session"` mode. Holding Shift while arrowing
starts a preview that is tracked by node id, so a `data` update may reorder,
replace, or delete rows — or collapse folders — mid-run without losing the
range. Releasing Shift commits; Escape or leaving the tree restores the saved
selection and logical focus. `onSelect` reports the complete surviving
selection, hidden rows included.
