# Relative 32-bit jump table with a guard for three entries.
# The fourth slot holds a valid code address offset and must not be treated
# as a table entry.
.text
.globl rel_bounds
.type rel_bounds,@function
rel_bounds:
 movl %edi,%edi
 cmpl $2,%edi
 ja .Ldefault
 leaq .Lrel_table(%rip),%rdx
 movslq (%rdx,%rdi,4),%rax
 addq %rdx,%rax
 jmp *%rax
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
.size rel_bounds,.-rel_bounds
.section .rodata
.p2align 2
.Lrel_table:
 .long .Lcase0-.Lrel_table
 .long .Lcase1-.Lrel_table
 .long .Lcase2-.Lrel_table
 .long .Ltail-.Lrel_table
