Source: https://github.com/go-chi/httprate
Revision: 641f4e2cce63a1dc4e7412e509791415813d5c29
License: MIT; see LICENSE.

Root production Go files and upstream tests are unchanged from the revision.
existing_behavior_test.go, this source note and task_support/run.sh are local support.
No concurrency admission feature or solution patch is included.

Vendored dependencies, with their original license files:
- github.com/zeebo/xxh3 v1.0.2, BSD-2-Clause
- github.com/klauspost/cpuid/v2 v2.2.10, MIT
- golang.org/x/sys v0.30.0, BSD-3-Clause

Versions and module checksums are retained in go.mod, go.sum and vendor/modules.txt.
Dependency file hashes and module provenance are listed in dependency-manifest.json.
The baseline uses local Go and -mod=vendor with GOPROXY=off, GOSUMDB=off.
