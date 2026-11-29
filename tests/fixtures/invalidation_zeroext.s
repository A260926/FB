# The index is compared as 32 bits but used with 64 bit addressing without a
# zero-extending write. The high 32 bits are unknown, so the 32 bit compare
# cannot bound the full register. The table must fall back to the heuristic
# and keep all four entries.
.text
.globl no_zeroext
.type no_zeroext,@function
no_zeroext:
 cmpl $1,%edi
 ja .Ldefault
 jmp *.Lzext_table(,%rdi,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Lcase2:
 movl $30,%eax
 ret
.Lcase3:
 movl $40,%eax
 ret
.Ldefault:
 movl $-1,%eax
 ret
.size no_zeroext,.-no_zeroext
.section .rodata
.p2align 3
.Lzext_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Lcase3
