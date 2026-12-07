Source: https://github.com/sarulabs/di
Commit: b5ae2490d139cb4c7ab627c1682e4c6650da7f88
License: MIT (see LICENSE).

All production Go files are unchanged from this commit. Only the library and its local production utilities are included. Upstream examples, images, CI files and test suites were not selected. The supplied task_support baseline uses the standard library.
go.mod omits upstream test-only testify and its transitive requirements; production code has no external imports.
