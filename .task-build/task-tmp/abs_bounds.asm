; Disassembly of file: tests/fixtures/abs_bounds.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global abs_bounds: function


SECTION .text   align=4 execute                         ; section number 1, code

abs_bounds:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 3                                  ; 0002 _ 83. FF, 03
        ja      ?_005                                   ; 0005 _ 77, 1F
; Note: Address is not rip-relative
        jmp     near [abs ?_006+rdi*8]                  ; 0007 _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 000E _ B8, 0000000A
        ret                                             ; 0013 _ C3

?_002:  mov     eax, 20                                 ; 0014 _ B8, 00000014
        ret                                             ; 0019 _ C3

?_003:  mov     eax, 30                                 ; 001A _ B8, 0000001E
        ret                                             ; 001F _ C3

?_004:  mov     eax, 40                                 ; 0020 _ B8, 00000028
        ret                                             ; 0025 _ C3
; abs_bounds End of function

?_005:  ; Local function
        mov     eax, 4294967295                         ; 0026 _ B8, FFFFFFFF
        ret                                             ; 002B _ C3

        mov     eax, 99                                 ; 002C _ B8, 00000063
        ret                                             ; 0031 _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_006:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq ?_003                                        ; 0010 _ 0000000000000000 (d)
        dq ?_004                                        ; 0018 _ 0000000000000000 (d)

        dq Unnamed_1_2C                                 ; 0020 _ 0000000000000000 (d)


