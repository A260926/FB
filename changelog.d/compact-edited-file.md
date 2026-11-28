### Added

- `mp4.CompactEditedFile` rewrites an edited progressive mp4 file so that only the media its edit lists present
  remains, rebuilding the per-sample tables and `mdat` without changing the input box tree or bytes, together
  with the `examples/editcompact` command
