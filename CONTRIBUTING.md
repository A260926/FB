# Contributing

Thanks for looking. Issues and pull requests are both welcome.

## The invariants

These are the reasons the project exists. A change that breaks one of them will be declined however good it is otherwise — please open an issue before writing the code.

1. **One file.** Everything ships as `index.html`. Someone should be able to save it and read a book on a plane.
2. **No dependencies.** No npm, no CDN, no bundler, no webfonts, no polyfills. If a browser can't do it natively, we do without.
3. **No network.** The app makes zero outbound requests. No analytics, no telemetry, no cover lookups, no "optional" sync.
4. **Local only.** Books never leave the device.

CI enforces 2, 3 and 4 mechanically — `tools/verify.mjs` fails the build on any external subresource or fetch.

## No DRM circumvention

This project reads unencrypted EPUB files. It will not accept code that decrypts Adobe ADEPT, Kindle KFX, or any other DRM scheme, regardless of jurisdiction or how it's framed. Such pull requests will be closed without discussion.

Reading files you already own in an open format is the entire scope.

## Test books

**Don't commit copyrighted EPUBs.** Use public domain files — [Standard Ebooks](https://standardebooks.org/) is excellent and produces very clean, spec-compliant EPUB 3, and [Project Gutenberg](https://www.gutenberg.org/) is good for messier real-world files.

A useful manual test set:

- a Standard Ebooks title (clean EPUB 3, nav document)
- a Gutenberg title (EPUB 2, NCX, inconsistent markup)
- something with heavy front matter, to check the progress percentage
- something with images in the text
- a fixed-layout book, to confirm it degrades rather than breaks

## Running it

There's nothing to build.

```sh
python3 -m http.server        # http://localhost:8000
node tools/verify.mjs         # what CI runs
```

## Style

The file is organised into numbered sections — keep new code in the section it belongs to, or add a section. Comments should explain *why*, particularly around the ZIP byte offsets and the column geometry, where the reasoning isn't recoverable from the code.

## Things that would genuinely help

- Fixed-layout EPUB support
- Proper EPUB CFI for reading positions
- Highlights and notes
- Nested table of contents
- RTL and vertical writing modes
- Real accessibility review — screen reader behaviour inside the paginated iframe is untested
- Testing on Safari and Firefox, which have had far less exercise than Chrome
