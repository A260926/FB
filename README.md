# Local TLS client integration

This self-contained subset retains the Mbed TLS public headers, production
libraries and bundled C cryptographic dependencies. Upstream program suites,
external assets and code generators are not needed by this build. The generated
release C files are retained. LICENSE and the licenses under 3rdparty apply to
their respective upstream sources. The added integration fixture, documentation
and build glue are provided under Apache-2.0.

Prerequisites: a C99 compiler, CMake 3.16 or newer, Bash and standard Unix tools.
No Python, Node, network service or dependency download is used by the build or
run scripts. Run `bash task_support/run.sh baseline` for the existing production
behavior. The fixture creates a transient certificate/key in memory and sends
real encrypted TLS records through fragmented memory transports. No certificate
or private-key files are input or output.

The opt-in authentication-context behavior is described in
`docs/authentication-context.md` and is not implemented in this initial source.
The target command is `bash task_support/run.sh target`. Add the requested C
test file and usage example before running it. Define `task_cases[]` and
`task_case_count` following `task_support/check.h`, with at least one nonempty
case in each of binding, persistence, lifecycle. Each case returns zero on
success and uses TASK_CHECK for its assertions. The runner rejects missing/empty
files, empty groups, cases with no assertions and early exit.

The provided policy_demo target consumer exercises the new API itself;
passing self-written tests alone cannot replace its handshake checks. Target
execution clears out/ and regenerates its policy and usage transcripts.
