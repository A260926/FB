; Disassembly of file: tests/fixtures/sub_bounds.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global sub_bounds: function


SECTION .text   align=4 execute                         ; section number 1, code

sub_bounds:; Function begin
        movsxd  rax, edi                                ; 0000 _ 48: 63. C7
        sub     rax, 10                                 ; 0003 _ 48: 83. E8, 0A
        cmp     rax, 2                                  ; 0007 _ 48: 83. F8, 02
        ja      ?_004                                   ; 000B _ 77, 19
; Note: Address is not rip-relative
        jmp     near [abs ?_005+rax*8]                  ; 000D _ FF. 24 C5, 00000000(d)

?_001:  mov     eax, 10                                 ; 0014 _ B8, 0000000A
        ret                                             ; 0019 _ C3

?_002:  mov     eax, 20                                 ; 001A _ B8, 00000014
        ret                                             ; 001F _ C3

?_003:  mov     eax, 30                                 ; 0020 _ B8, 0000001E
        ret                                             ; 0025 _ C3
; sub_bounds End of function

?_004:  ; Local function
        mov     eax, 4294967295                         ; 0026 _ B8, FFFFFFFF
        ret                                             ; 002B _ C3

        mov     eax, 99                                 ; 002C _ B8, 00000063
        ret                                             ; 0031 _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_005:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_003                                        ; 0010 _ 0000000000000000 (d)

        dq Unnamed_1_2C                                 ; 0018 _ 0000000000000000 (d)


