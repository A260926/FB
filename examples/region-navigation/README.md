# Region navigation example

A database-free Fir application showing optional page-region navigation. The
filter links update only the `themes` region (marked with
`data-fir-navigation="themes"`) through a GET request, while the address bar,
browser history and the region-external favorite/input controls keep working
normally.

## What it demonstrates

- `fir.NavigationRegion("themes")` opts a real Route into region navigation.
- The page is rendered by the Route's `OnLoad` handler from the `theme` query
  parameter, so opening or refreshing a URL always produces the same content.
- An ordinary GET returns the full page; a GET carrying
  `X-FIR-MODE: navigation` and `X-FIR-NAVIGATION: themes` returns
  `{region, title, html}` containing just the region root.
- The Alpine plugin morphs only the region root, leaving the favorite button
  and the text input outside the region (their DOM instances and values)
  untouched.
- A failed navigation (the "missing" palette) keeps the previous content and
  address and dispatches `fir:navigation:error`.

## Run it

```sh
go run -mod=vendor ./examples/region-navigation
```

Then open the printed URL and click the palette filters; use the browser back
and forward buttons to see each entry re-render and restore its scroll
position.

## Automated round trip

```sh
node examples/region-navigation/self-test.mjs
```

The self-test starts the Go server, drives a real headless Chrome session
through filter clicks, back/forward, a failed navigation and the region-external
favorite control, and then shuts everything down.
