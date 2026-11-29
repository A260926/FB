# Range guard using jae instead of ja. jae on imm means the index is >= imm on
# the out-of-range branch, so the fall-through path has index < imm, giving
# imm entries. The table has exactly imm = 3 entries; a valid fourth address
# follows and must not be a case.
.text
.globl jae_bounds
.type jae_bounds,@function
jae_bounds:
 movl %edi,%edi
 cmpl $3,%edi
 jae .Ldefault
 jmp *.Ljae_table(,%rdi,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Lcase2:
 movl $30,%eax
 ret
.Ldefault:
 movl $-1,%eax
 ret
.Ltail:
 movl $99,%eax
 ret
.size jae_bounds,.-jae_bounds
.section .rodata
.p2align 3
.Ljae_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Ltail
