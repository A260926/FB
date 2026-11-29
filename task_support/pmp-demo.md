examples/pmp_audit.cc accepts exactly INPUT.bin OUTPUT.txt. Read binary into bytes,
call Analyze with all-zero State and protection range [0x1000,0x1020).
Write COMPLETE <0|1> then, for each CSR event, STEP <offset> WX <count>.
count is the number of that event's canonical spans with both W and X set.
For each such span write SPAN <lo> <hi> <winner>, in canonical order.
Use decimal integers and LF. On incomplete analysis exit2, on IO/error exit nonzero.
The included demo.bin is six legal RV32 instructions that configure pmpaddr0,
open RWX and then remove W. It is data to analyze, never executed on the host.
Expected text is in demo.expected. The report must come from the new production
Analyze API; it cannot be a fixed transcript. Preserve inputs unchanged.
