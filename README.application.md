# Session application

Requires Go 1.20+ and Node 18+ only. No third-party runtime packages.
`bash task_support/run.sh baseline` runs the existing application plus upstream tests.
`bash task_support/run.sh target` runs the three required groups with -race, existing
tests, the independent HTTP API consumer and the new application example. Use
 task_support/taskcheck.Run and c.Check for new named groups. See app/CONTRACT.md.
All root SCS Go source/tests and memstore/mockstore files are unchanged upstream files;
app/ and task_support/ are author additions. Optional external backend modules are not
needed by this application and are retained only in the author's source Git checkout.

Author additions in this seed are provided under the same license as the upstream module.
