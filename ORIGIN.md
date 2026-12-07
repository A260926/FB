Production source: https://github.com/shipshapecode/tether
Revision: 797a08dec127f07ae28d5b3f99700a338faddaf8 (v1.4.7), MIT.
src/js/{utils,tether,constraint,abutment,shift}.js, LICENSE, README.md and
gulpfile.js are unchanged upstream files. gulpfile.js is provenance for module
ordering; it is not used for the offline build. tools/bundle.mjs uses the fixed
vendored Babel block-scoping transform and concatenates unchanged source units
in that order. No positioning algorithm is implemented in tools or fixtures.
@babel/standalone 7.28.5 is included with LICENSE, package metadata and ORIGIN.json.
Node and installed Chrome or Chromium are required; CHROME_BIN selects the browser.
The runner uses a temporary profile and single-process headless mode.
Run node tools/check.mjs baseline. Future browser cases belong in
tests/clipping.html; the same runner's target mode loads that page and requires
a JSON report in pre#result with ok:true and at least two observations.
