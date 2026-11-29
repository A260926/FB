# Index normalization by subtraction before the guard. The compiler subtracts
# the lower bound from the switch value and then guards the result. Only the
# normalized value is bounded; the original input is not needed. The table has
# three entries.
.text
.globl sub_bounds
.type sub_bounds,@function
sub_bounds:
 movslq %edi,%rax
 subq $10,%rax
 cmpq $2,%rax
 ja .Ldefault
 jmp *.Lsub_table(,%rax,8)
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
.size sub_bounds,.-sub_bounds
.section .rodata
.p2align 3
.Lsub_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Ltail
