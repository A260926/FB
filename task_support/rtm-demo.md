examples/rtm_audit.c builds a C example taking exactly INPUT.bin OUTPUT.txt.
Use the public analyzer with code base 0x1000, entry 0, zero initial GPRs,
one cell {address=0x2001,value=3}, max_states=4096, max_depth=8.
Write UTF-8 text lines: COMPLETE <0|1>, then TERM <pc-offset> <RAX> <cell-value>
for each terminal, sorted by pc-offset, RAX, cell value, using decimal numbers.
Nonzero analyzer error or file error exits nonzero; an incomplete report exits 2.
The supplied demo.bin is NOP;RET, so expected output is exactly:
COMPLETE 1
TERM 1 0 3
