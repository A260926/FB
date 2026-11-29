# Absolute 8-byte jump table with a guard for four entries.
# The fifth table slot holds a valid code address (.Ltail) and must not be
# interpreted as a table entry because the guard proves four entries.
.text
.globl abs_bounds
.type abs_bounds,@function
abs_bounds:
 movl %edi,%edi
 cmpl $3,%edi
 ja .Ldefault
 jmp *.Labs_table(,%rdi,8)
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
.Ltail:
 movl $99,%eax
 ret
.size abs_bounds,.-abs_bounds
.section .rodata
.p2align 3
.Labs_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Lcase3
 .quad .Ltail
