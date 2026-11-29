# Range guard invalidated by a flags-changing instruction. The `add` after the
# compare changes the flags and writes the index, so neither the fall-through
# proof nor the compare stays valid. The heuristic must find all four entries.
.text
.globl flags_clobber
.type flags_clobber,@function
flags_clobber:
 movl %edi,%edi
 cmpl $1,%edi
 ja .Ldefault
 addl $1,%edi
 jmp *.Lflag_table(,%rdi,8)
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
.size flags_clobber,.-flags_clobber
.section .rodata
.p2align 3
.Lflag_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Lcase3
