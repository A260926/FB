; Disassembly of file: tests/fixtures/plain_table.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global plain_table: function


SECTION .text   align=4 execute                         ; section number 1, code

plain_table:; Function begin
; Note: Address is not rip-relative
        jmp     near [abs ?_004+rdi*8]                  ; 0000 _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 0007 _ B8, 0000000A
        ret                                             ; 000C _ C3

?_002:  mov     eax, 20                                 ; 000D _ B8, 00000014
        ret                                             ; 0012 _ C3
; plain_table End of function

?_001:  ; Local function

?_002:  ; Local function

?_003:  ; Local function
        mov     eax, 30                                 ; 0013 _ B8, 0000001E
        ret                                             ; 0018 _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_004:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_003                                        ; 0010 _ 0000000000000000 (d)

        dq ?_004                                        ; 0018 _ 0000000000000000 (d)


